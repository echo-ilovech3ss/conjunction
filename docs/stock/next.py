"""Read the stock plan and show one dependency-ready task. No side effects."""
import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load_plan(root):
    sections, recipes, tasks = {}, {}, {}
    for filename in ("SPEC.md", "ENERGY.md"):
        parts = re.split(r"(?m)^## (?=[SE]\d+\.)", (root / filename).read_text("utf-8"))
        for part in parts[1:]:
            key = part.split(".", 1)[0]
            require(key not in sections, f"Duplicate section {key}")
            sections[key] = part.strip()
    guide = (root / "README.md").read_text("utf-8")
    for key, value in re.findall(r"(?m)^\| ([A-Z]+) \| (.+) \|$", guide):
        require(key not in recipes, f"Duplicate recipe {key}")
        recipes[key] = value
    for line in (root / "PLAN.md").read_text("utf-8").splitlines():
        if not line.startswith("|") or line.startswith(("| ID |", "|---")):
            continue
        fields = [field.strip() for field in line.strip("|").split("|")]
        require(len(fields) == 7 and all(fields), f"Invalid task row {line}")
        key, needs, read, check, paths, action, proof = fields
        require(re.fullmatch(r"[A-Z]\d{2}", key) and key not in tasks, f"Invalid or duplicate ID {key}")
        deps = [] if needs == "-" else needs.split()
        require(all(dep in tasks for dep in deps), f"{key} needs a missing or later task")
        require(check in recipes, f"{key} unknown check {check}")
        require(all(s in sections for s in read.split()), f"{key} unknown reading {read}")
        tasks[key] = (deps, read.split(), check, paths, action, proof)
    require("R04" in tasks, "Missing release review")
    linked = {"R04"}
    for key in reversed(tasks):
        if key in linked:
            linked.update(tasks[key][0])
    require(linked == set(tasks), f"Outside release dependencies {sorted(set(tasks) - linked)}")
    return tasks, sections, recipes


def records(root, tasks):
    result = {}
    for path in sorted((root / "progress").glob("*.json")):
        key = path.stem
        require(key in tasks, f"Unknown task record {path.name}")
        data = json.loads(path.read_text("utf-8-sig"))
        require(isinstance(data, dict), f"{key} needs a JSON object")
        state = data.get("state")
        require(state in ("working", "blocked", "passed"), f"{key} invalid state")
        required = ["summary", "next"]
        if state == "passed":
            required = ["summary", "revision", "environment", "commands", "observed"]
            files = data.get("evidence")
            require(isinstance(files, list) and files, f"{key} missing evidence")
            base = (root / "evidence" / key).resolve()
            require(base.parent == root / "evidence" and base.name == key, f"{key} unsafe directory")
            for name in files:
                require(isinstance(name, str) and name.strip(), f"{key} invalid artifact")
                path = base / name
                require(path.parent == base and path.resolve().parent == base
                        and not Path(name).is_absolute() and not path.is_symlink()
                        and path.is_file() and path.stat().st_size, f"{key} invalid evidence {name}")
        for field in required:
            require(isinstance(data.get(field), str) and data[field].strip(), f"{key} missing {field}")
        result[key] = data
    passed = {k for k, v in result.items() if v["state"] == "passed"}
    for key, data in result.items():
        missing = set(tasks[key][0]) - passed
        require(data["state"] == "blocked" or not missing, f"{key} needs {sorted(missing)}")
    return result, passed


def run(root, command, key=None):
    tasks, sections, recipes = load_plan(root)
    progress, passed = records(root, tasks)
    states = {k: progress.get(k, {}).get("state", "pending") for k in tasks}
    ready = [k for k in tasks if states[k] in ("working", "pending") and set(tasks[k][0]) <= passed]
    ready.sort(key=lambda k: states[k] != "working")
    print(f"{len(tasks)} tasks, {len(passed)} recorded passes, {len(ready)} ready, "
          f"{list(states.values()).count('blocked')} blocked")
    if command == "check":
        return
    if command == "status":
        for task, state in states.items():
            waiting = sorted(set(tasks[task][0]) - passed)
            print(task, state, "waiting for " + " ".join(waiting) if waiting else "",
                  progress.get(task, {}).get("next", ""))
        return
    if command == "next":
        if not ready:
            print("All records passed. Review release evidence." if len(passed) == len(tasks)
                  else "No ready work. Run status to identify blockers.")
            return
        key = ready[0]
    require(key in tasks, f"Unknown task {key}")
    deps, reading, check, paths, action, proof = tasks[key]
    print(key, states[key], "READY" if key in ready else "PREVIEW ONLY")
    print("Prerequisites:", ", ".join(deps) or "none")
    if key in progress:
        print(progress[key]["summary"], progress[key].get("next", ""))
    print("Start:", paths, "\nDeliver:", action, "\nProve:", proof)
    print("Check:", check, recipes[check])
    if check == "QT":
        print(recipes["VM"])
    print("Follow docs/stock/README.md working rules and progress record format.")
    print("Save proof under docs/stock/evidence/" + key + "/ and record docs/stock/progress/" + key + ".json.")
    print("No unrun checks, erased work or relaxed gates. Run python docs/stock/next.py check.")
    for section in reading:
        print("\n" + sections[section])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("check", "status", "show", "next"))
    parser.add_argument("task", nargs="?")
    args = parser.parse_args()
    if (args.command == "show") != bool(args.task):
        parser.error("Only show takes a task ID, and it requires one.")
    try:
        run(HERE, args.command, args.task)
    except (ValueError, OSError) as exc:
        sys.exit(f"Plan error: {exc}")
