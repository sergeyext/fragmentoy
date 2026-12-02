#!/usr/bin/env python3

from pathlib import Path
import sys


MAX_LINE_LENGTH = 120


def validate_structure(message: str) -> list[str]:
    lines = message.splitlines()
    errors: list[str] = []

    if not lines or not lines[0].strip():
        errors.append("line 1 must contain a commit summary")

    if len(lines) < 2 or lines[1] != "":
        errors.append("line 2 must be the single blank line between summary and body")

    body = lines[2:] if len(lines) >= 2 else []
    if not body or not any(line.strip() for line in body):
        errors.append("a non-empty commit body is required starting on line 3")
    else:
        for line_number, line in enumerate(body, start=3):
            if not line.strip():
                errors.append(
                    f"line {line_number} is blank; blank lines inside the commit body are not allowed"
                )

    for line_number, line in enumerate(lines, start=1):
        if len(line) > MAX_LINE_LENGTH:
            errors.append(
                f"line {line_number} is {len(line)} characters; maximum is {MAX_LINE_LENGTH}"
            )

    return errors


def main() -> int:
    if len(sys.argv) != 2:
        print(f"usage: {Path(sys.argv[0]).name} <commit-message-file>", file=sys.stderr)
        return 2

    message_path = Path(sys.argv[1]).resolve()
    if not message_path.is_file():
        print(f"commit message file not found: {message_path}", file=sys.stderr)
        return 2

    try:
        message = message_path.read_text(encoding="utf-8")
    except UnicodeDecodeError as error:
        print(f"commit message must be UTF-8: {error}", file=sys.stderr)
        return 2

    errors = validate_structure(message)
    if errors:
        for error in errors:
            print(f"commit message error: {error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
