#!/usr/bin/env python

import argparse
import re
import subprocess
import sys
from pathlib import Path


REPO = Path(__file__).resolve().parent
MAIN_CPP = REPO / "src" / "main.cpp"
BUILD_DIR = REPO / "build"
BRANCH = "main"

# Find:
# app.setApplicationVersion("1.0.4");
VERSION_PATTERN = r'app\.setApplicationVersion\("(\d+)\.(\d+)\.(\d+)"\);'

DESCRIPTION = """\
Release a new version of MathDoc.

Commit your work first. This script then
  1. checks that everything is committed, that you are on 'main', that
     'main' contains everything from GitHub and that the version is unused
  2. increases the version number in src/main.cpp
  3. builds the program in build/ (if that fails, the version is restored)
  4. commits the new version number with COMMIT_MESSAGE and tags it
  5. pushes 'main' and the tag, so that GitHub builds and publishes the release
"""

EXAMPLES = """\
examples:
  release_new_version.py "Fixed a crash on deletion"     1.0.12 -> 1.0.13
  release_new_version.py --minor "Added bar charts"      1.0.12 -> 1.1.0
  release_new_version.py --major "New file format"       1.0.12 -> 2.0.0
  release_new_version.py --dry-run "Fixed a crash"       only run the checks
"""


def fail(message):
    print(f"\nError: {message}", file=sys.stderr)
    sys.exit(1)


def run(*command):
    command = [str(part) for part in command]
    print(f"$ {' '.join(command)}", flush=True)
    return subprocess.run(command, cwd=REPO).returncode == 0


def git_output(*arguments):
    result = subprocess.run(["git", *arguments], cwd=REPO, stdout=subprocess.PIPE, text=True)
    if result.returncode != 0:
        fail(f"'git {' '.join(arguments)}' failed.")
    return result.stdout.strip()


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=DESCRIPTION,
        epilog=EXAMPLES,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )
    parser.add_argument("message", nargs="*", metavar="COMMIT_MESSAGE",
                        help="message for the release commit")
    part = parser.add_mutually_exclusive_group()
    part.add_argument("--minor", action="store_true",
                      help="increase the second number instead of the third")
    part.add_argument("--major", action="store_true",
                      help="increase the first number instead of the third")
    parser.add_argument("--dry-run", action="store_true",
                        help="only run the checks, do not change or push anything")
    arguments = parser.parse_args()
    arguments.message = " ".join(arguments.message).strip()

    if not arguments.message:
        parser.print_help()
        sys.exit(1)

    return arguments


def next_version(content, arguments):
    match = re.search(VERSION_PATTERN, content)
    if not match:
        fail(f"Could not find the application version in {MAIN_CPP}")

    major, minor, patch = (int(number) for number in match.groups())
    if arguments.major:
        return f"{major + 1}.0.0"
    if arguments.minor:
        return f"{major}.{minor + 1}.0"
    return f"{major}.{minor}.{patch + 1}"


def check_repository(tag):
    branch = git_output("branch", "--show-current")
    if branch != BRANCH:
        fail(f"You are on '{branch or 'no branch'}', but releases are made from '{BRANCH}'.")

    changes = git_output("status", "--short")
    if changes:
        fail(f"There are uncommitted changes. Commit them first:\n{changes}")

    if not run("git", "fetch", "origin", BRANCH):
        fail("Could not reach GitHub.")
    if git_output("rev-list", "--count", f"HEAD..origin/{BRANCH}") != "0":
        fail("GitHub has commits that are missing here. Run 'git pull' first.")

    if git_output("tag", "--list", tag) or git_output("ls-remote", "origin", f"refs/tags/{tag}"):
        fail(f"The tag {tag} already exists.")


def build():
    return (run("cmake", "-S", REPO, "-B", BUILD_DIR, "-DCMAKE_BUILD_TYPE=Release")
            and run("cmake", "--build", BUILD_DIR, "--parallel"))


def main():
    arguments = parse_arguments()

    # Bytes keep the line endings of the file unchanged
    original = MAIN_CPP.read_bytes()
    content = original.decode("utf-8")
    version = next_version(content, arguments)
    tag = f"v{version}"

    check_repository(tag)

    if arguments.dry_run:
        print(f"\nAll checks passed. The next release would be {tag}.")
        return

    new_line = f'app.setApplicationVersion("{version}");'
    committed = False
    try:
        MAIN_CPP.write_bytes(re.sub(VERSION_PATTERN, new_line, content, count=1).encode("utf-8"))
        print(f"Updated application version to {version}")

        if not build():
            fail("The build failed. Nothing was committed or pushed.")
        if not run("git", "commit", "-m", arguments.message, "--", MAIN_CPP):
            fail("The commit failed. Nothing was pushed.")
        committed = True
    finally:
        if not committed:
            MAIN_CPP.write_bytes(original)
            print("Restored the old version number.")

    push = ["git", "push", "--atomic", "origin", BRANCH, f"refs/tags/{tag}"]
    if not run("git", "tag", tag):
        fail(f"Could not create the tag. To finish the release, run:\n"
             f"  git tag {tag}\n  {' '.join(push)}")
    if not run(*push):
        fail(f"The push failed. {tag} is committed and tagged on this computer only.\n"
             f"Do not run this script again for it. To finish the release, run:\n  {' '.join(push)}")

    print(f"\n{tag} was pushed. GitHub is now building the release.")


if __name__ == "__main__":
    main()
