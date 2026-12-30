from collections import Counter
from pathlib import Path
from subprocess import run, Popen, PIPE
from tempfile import TemporaryDirectory
import csv
import fcntl
import os
import select
import time
import re
import sys

PROJECT_ROOT = Path(__file__).resolve().parents[3]
BINARY = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else PROJECT_ROOT / "bank_system"
if not BINARY.is_file():
    sys.exit(f"Executable not found: {BINARY}. Run make in the project root first.")
HEADER = "BANK_STATE\t1\n"


def execute(path, entries, workers=3, ok=True):
    commands = "".join(f"{entry}\n" for entry in entries)
    result = run([str(BINARY), "--data-dir", str(path), "--workers", str(workers)],
                 input=commands, text=True, capture_output=True, timeout=90)
    if ok:
        assert result.returncode == 0, (result.stderr, result.stdout[-3000:])
        assert "[SYSTEM] Shutdown complete." in result.stdout
    else:
        assert result.returncode != 0, result.stdout[-3000:]
    return result


def balances(path):
    rows = (path / "accounts.txt").read_text().splitlines()
    return {int(a): (int(c), int(b)) for a, c, b in (r.split("\t") for r in rows)}


def customers(path):
    rows = (path / "customers.txt").read_text().splitlines()
    return {int(i): n for i, n in (r.split("\t", 1) for r in rows)}


def history(path):
    with (path / "transaction_history.txt").open() as file:
        return list(csv.DictReader(file, delimiter="\t"))


def check_records(path, count, expected_success, expected_rejected):
    records = history(path)
    assert len(records) == count, (len(records), count)
    ids = [int(t["ID"]) for t in records]
    assert ids == list(range(1, count + 1))
    assert Counter(t["Status"] for t in records) == Counter(
        {"SUCCESS": expected_success, "REJECTED": expected_rejected})
    logs = (path / "transactions.log").read_text().splitlines()
    assert len(logs) == count, (len(logs), count)
    assert Counter(int(re.match(r"TX=(\d+) ", line).group(1)) for line in logs) == Counter(ids)
    by_id = {int(t["ID"]): t for t in records}
    for line in logs:
        record = by_id[int(re.match(r"TX=(\d+) ", line).group(1))]
        assert f" | {record['Status']} | Reason={record['Reason']} | " in line
    assert all(t["Created UTC"] and t["Completed UTC"] for t in records)
    return records


def create_customer(name):
    return [1, name]


def create_account(owner, amount):
    return [2, owner, amount]


def single(kind, customer, source, amount, destination=None):
    return [kind + 5, customer, source] + ([destination] if kind == 3 else []) + [amount]


def batch(records, wait):
    entries = [9, len(records)]
    for kind, customer, source, destination, amount in records:
        entries.extend([kind, customer, source])
        if kind == 3:
            entries.append(destination)
        entries.append(amount)
    entries.append(wait)
    return entries


def test_menu_and_restart(root):
    path = root / "menu"
    entries = ["bad", 22, 1, "", 2, 999]
    entries += create_customer("Ali Khan") + create_account(1, 5000)
    entries += create_customer("Sara Ahmed") + create_account(2, 3000)
    entries += create_customer("Hassan") + create_account(3, 2**63 - 2)
    entries += [2, 1, -10, 100]
    entries += [3, 0, 3, 2, 3, 999, 4, 5, 101, 5, 999]
    entries += single(1, 1, 101, 1000)
    entries += single(2, 1, 101, 200)
    entries += single(3, 1, 101, 300, 102)
    entries += single(1, 999, 101, 1)
    entries += single(1, 1, 999, 1)
    entries += single(2, 2, 101, 1)
    entries += single(1, 1, 101, 0)
    entries += single(2, 1, 101, -10)
    entries += single(2, 1, 101, 999999)
    entries += single(3, 1, 101, 1, 101)
    entries += single(1, 3, 103, 2)
    entries += single(1, 3, 103, 1)
    entries += single(3, 1, 101, 1, 103)
    entries += single(3, 1, 101, 1, 999)
    entries += [10, 1, 10, 999, 11, 102, 12, 13, 0, 5, 14, 15]
    result = execute(path, entries)
    assert "Customer ID=1 | Name=Ali Khan" in result.stdout
    assert "Account ID=104 | Customer ID=1 | Balance=100" in result.stdout
    assert "Transaction history for Account 102" in result.stdout
    assert "Worker threads configured: 5" in result.stdout
    assert "Worker threads: 5" in result.stdout
    assert "Transaction not found" in result.stdout
    assert "Account not found" in result.stdout and "Customer not found" in result.stdout
    assert "[ERROR] Enter a whole number" in result.stdout
    assert balances(path) == {101: (1, 5500), 102: (2, 3300),
                              103: (3, 2**63 - 1), 104: (1, 100)}
    assert customers(path) == {1: "Ali Khan", 2: "Sara Ahmed", 3: "Hassan"}
    records = check_records(path, 14, 4, 10)
    assert [t["Reason"] for t in records] == [
        "NONE", "NONE", "NONE", "INVALID_CUSTOMER", "INVALID_ACCOUNT",
        "ACCOUNT_NOT_OWNED", "INVALID_AMOUNT", "INVALID_AMOUNT",
        "INSUFFICIENT_FUNDS", "SAME_ACCOUNT", "BALANCE_OVERFLOW", "NONE",
        "BALANCE_OVERFLOW", "INVALID_ACCOUNT",
    ]
    assert records[3]["Producer pthread"] == "0"
    assert all(int(t["Worker pthread"]) > 0 for t in records if t["ID"] != "4")

    next_entries = [3, 1, 5, 101, 10, 1, 11, 102, 12]
    next_entries += create_customer("New Customer") + create_account(4, 10)
    next_entries += single(1, 4, 105, 5) + [15]
    restarted = execute(path, next_entries)
    assert "Loaded 3 customers, 4 accounts, 14 past transactions" in restarted.stdout
    assert "Customer ID=4" in restarted.stdout
    assert "Account ID=105" in restarted.stdout
    assert "Transaction ID=15" in restarted.stdout
    assert balances(path)[105] == (4, 15)
    check_records(path, 15, 5, 10)
    print("PASS: all individual menu actions, validation reasons and restart IDs")


def test_parallel(root):
    path = root / "parallel"
    entries = []
    for i, amount in enumerate([10000, 10000, 100, 0, 2**63 - 2], 1):
        entries.extend(create_customer(f"Customer {i}"))
        entries.extend(create_account(i, amount))

    requests = []
    for _ in range(1000):
        requests.extend([(3, 1, 101, 102, 1), (3, 2, 102, 101, 1)])
    requests.extend([(2, 3, 103, 0, 1)] * 400)
    requests.extend([(1, 4, 104, 0, 1)] * 2000)
    requests.extend([(1, 5, 105, 0, 1)] * 10)
    requests.extend([(3, 1, 101, 101, 1), (1, 4, 999, 0, 1),
                     (2, 2, 102, 0, 0), (1, 1, 101, 0, -1),
                     (3, 1, 101, 102, 999999), (3, 1, 101, 999, 5),
                     (3, 1, 101, 105, 2)])
    assert len(requests) == 4417
    entries.extend(batch(requests, 1))
    entries.extend([14])
    entries.extend(batch([(1, 4, 104, 0, 1)] * 600, 0))
    entries.extend([14, 13, 4, 14, 15])
    result = execute(path, entries, workers=6)

    assert "[BATCH] Completed 4101 successful, 316 rejected." in result.stdout
    assert "Worker threads configured: 4" in result.stdout
    peaks = [int(n) for n in re.findall(r"Peak concurrent workers=(\d+)", result.stdout)]
    assert max(peaks) >= 2, peaks
    assert "Peak occupancy=5" in result.stdout
    assert max(map(int, re.findall(r"Condition waits: producer=(\d+)", result.stdout))) > 0
    records = check_records(path, 5017, 4701, 316)
    assert len({t["Producer pthread"] for t in records if t["Producer pthread"] != "0"}) >= 5
    assert len({t["Worker"] for t in records[:4417]}) >= 2
    assert balances(path) == {101: (1, 10000), 102: (2, 10000),
                              103: (3, 0), 104: (4, 2600), 105: (5, 2**63 - 1)}
    assert sum(t["Status"] == "SUCCESS" and t["Source"] == "103" for t in records) == 100
    print(f"PASS: 5017 submitted requests, peak {max(peaks)} busy workers, capacity 5, exact logs and balances")


def test_async_exit(root):
    path = root / "exit"
    entries = create_customer("Exit test") + create_account(1, 0)
    entries += batch([(1, 1, 101, 0, 1)] * 750, 0)
    result = execute(path, entries)  # EOF requests a graceful drain.
    assert "[SYSTEM] Input closed." in result.stdout
    check_records(path, 750, 750, 0)
    assert balances(path)[101] == (1, 750)
    print("PASS: EOF drains background requests and joins all threads")


def test_legacy(root):
    path = root / "legacy"
    path.mkdir()
    (path / "accounts.txt").write_text("101 5000\n102 8000\n103 12000\n")
    pending = "1 DEPOSIT 101 0 500\n2 TRANSFER 101 102 200\n3 WITHDRAW 102 0 5000\n"
    (path / "transactions.txt").write_text(pending)
    result = execute(path, [3, 0, 4, 12, 15])
    assert "Preserved 3 legacy accounts" in result.stdout
    assert balances(path) == {101: (1, 5000), 102: (2, 8000), 103: (3, 12000)}
    assert (path / "transactions.txt").read_text() == pending
    assert history(path) == []
    print("PASS: legacy IDs and balances preserved without automatic transaction replay")


def test_files(root):
    bad = [
        HEADER + "C\t1\tAli\nC\t1\tDuplicate\n",
        HEADER + "C\t1\tAli\nA\t101\t1\t50\nA\t101\t1\t99\n",
        HEADER + "A\t101\t99\t50\n",
        HEADER + "C\t1\tAli\nA\t101\t1\t-10\n",
        "BAD HEADER\n",
    ]
    for index, contents in enumerate(bad):
        path = root / f"bad{index}"
        path.mkdir()
        (path / "bank_state.txt").write_text(contents)
        result = execute(path, [15], ok=False)
        assert "Could not load data" in result.stderr
        assert (path / "bank_state.txt").read_text() == contents
        assert not (path / "transactions.log").exists()

    old = root / "badlegacy"
    old.mkdir()
    (old / "accounts.txt").write_text("101 5\n101 6\n")
    execute(old, [15], ok=False)
    assert (old / "accounts.txt").read_text() == "101 5\n101 6\n"

    missing = root / "missing"
    missing.mkdir()
    (missing / "customers.txt").write_text("1\tAli\n")
    execute(missing, [15], ok=False)
    assert not (missing / "bank_state.txt").exists()

    locked = root / "locked"
    locked.mkdir()
    with (locked / "bank.lock").open("w") as file:
        fcntl.lockf(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        result = execute(locked, [15], ok=False)
        assert "Cannot lock data directory" in result.stderr

    logerror = root / "logerror"
    logerror.mkdir()
    (logerror / "transactions.log").mkdir()
    result = execute(logerror, [15], ok=False)
    assert "transactions.log" in result.stderr
    assert not (logerror / "bank_state.txt").exists()

    if Path("/dev/full").exists():
        logfull = root / "logfull"
        logfull.mkdir()
        (logfull / "transactions.log").symlink_to("/dev/full")
        result = execute(logfull, create_customer("File failure") +
                         create_account(1, 0) + single(1, 1, 101, 10) + [15], ok=False)
        assert "Transaction log write/close failed" in result.stderr
        assert balances(logfull)[101] == (1, 10)
        assert history(logfull)[0]["Status"] == "SUCCESS"

    orphan = root / "orphanlog"
    orphan.mkdir()
    (orphan / "bank_state.txt").write_text(HEADER)
    (orphan / "transactions.log").write_text("TX=7 | unfinished checkpoint\n")
    result = execute(orphan, [15], ok=False)
    assert "beyond the saved checkpoint" in result.stderr
    assert (orphan / "bank_state.txt").read_text() == HEADER

    duplicate = root / "duplicatetx"
    execute(duplicate, create_customer("Duplicate test") +
            create_account(1, 0) + single(1, 1, 101, 1) + [15])
    snapshot = duplicate / "bank_state.txt"
    text = snapshot.read_text()
    tx = next(row for row in text.splitlines() if row.startswith("T\t"))
    snapshot.write_text(text + tx + "\n")
    result = execute(duplicate, [15], ok=False)
    assert "Could not load data" in result.stderr
    assert snapshot.read_text() == text + tx + "\n"

    print("PASS: malformed/duplicate data, lock conflicts, stale checkpoint and logger failures")


def test_save_error(root):
    path = root / "saveerror"
    process = Popen([str(BINARY), "--data-dir", str(path)], stdin=PIPE,
                    stdout=PIPE, stderr=PIPE)
    observed = b""
    try:
        deadline = time.monotonic() + 15
        while b"Enter your choice: " not in observed:
            remaining = deadline - time.monotonic()
            assert remaining > 0, observed
            ready, _, _ = select.select([process.stdout], [], [], remaining)
            assert ready, observed
            data = os.read(process.stdout.fileno(), 4096)
            assert data, observed
            observed += data

        # Force a rename failure after startup, in this isolated test directory.
        (path / "bank_state.txt").mkdir()
        output, error = process.communicate(b"15\n", timeout=30)
        assert process.returncode != 0, observed + output
        assert b"Final persistence failed" in error
        assert (path / "bank_state.txt").is_dir()
        assert not (path / "customers.txt").exists()
        assert not list(path.glob("bank_state.txt.tmp.*"))
    finally:
        if process.poll() is None:
            process.kill()
            process.communicate()
    print("PASS: failed atomic save leaves previous path and removes temporary file")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="interactive-bank-") as directory:
        root = Path(directory)
        test_menu_and_restart(root)
        test_parallel(root)
        test_async_exit(root)
        test_legacy(root)
        test_files(root)
        test_save_error(root)
    print("All interactive banking tests passed.")
