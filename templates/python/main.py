#!/usr/bin/env python3
"""Entry point of @@{app.name|comment}. Start it with ./run.sh or: python3 main.py"""
import sys

if sys.version_info < (3, 11):
    sys.exit("This program needs Python 3.11 or newer.")

@@if kind.cli
from app.cli import main
@@elif kind.tui
from app.tui import main
@@elif gui
from app.gui import main
@@else
from app.server import main
@@end

if __name__ == "__main__":
    sys.exit(main())
