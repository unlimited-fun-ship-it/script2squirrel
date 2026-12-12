#!/usr/bin/env python3
"""Backward-compatible alias for totalwar_script_converter.py."""
from totalwar_script_converter import main
import sys

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
