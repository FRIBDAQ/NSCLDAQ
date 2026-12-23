#    This software is Copyright by the Board of Trustees of Michigan
#    State University (c) Copyright 2014, 2026
#
#    You may use this software under the terms of the GNU public license
#    (GPL).  The terms of this license are described at:
#
#     http://www.gnu.org/licenses/gpl.txt
#
#	     FRIB
#	     Michigan State University
#	     East Lansing, MI 48824-1321

"""Python equivalent of usb/vmusb/controlpanels/client.tcl."""

from __future__ import annotations

import socket
import tkinter as tk
from pathlib import Path
from tkinter import messagebox, ttk

DEFAULT_CONTROL_PORT = 27000
DEFAULT_PORT_MANAGER_PORT = 30000
PORT_MANAGER_PORT_FILE = Path("/var/tmp/daqportmgr/listen.port")


class ControlClient:
    """Client for the VMUSB slow-controls server."""

    def __init__(self, server: str = "localhost", port: int = DEFAULT_CONTROL_PORT):
        self.server = server
        self.port = int(port)
        self._socket = socket.create_connection((server, self.port))
        self._reader = self._socket.makefile("r", encoding="utf-8", newline="\n")

    def _request(self, command: str) -> str:
        if self._socket is None:
            raise ConnectionError("USB control client has lost connection to server")

        self._socket.sendall((command + "\n").encode("utf-8"))
        response = self._reader.readline()
        if response == "":
            raise ConnectionError("USB control client has lost connection to server")
        return response.rstrip("\r\n")

    def get(self, device: str, channel: str) -> str:
        return self._request(f"Get {device} {channel}")

    def set(self, device: str, channel: str, value: str) -> str:
        return self._request(f"Set {device} {channel} {value}")

    def update(self, device: str) -> str:
        return self._request(f"Update {device}")

    def monitor(self, device: str) -> str:
        return self._request(f"mon {device}")

    # Keep the Tcl method names available for callers ported with minimal changes.
    Get = get
    Set = set
    Update = update
    Monitor = monitor

    def close(self) -> None:
        if self._socket is not None:
            self._reader.close()
            self._socket.close()
            self._socket = None

    def __enter__(self) -> ControlClient:
        return self

    def __exit__(self, *_exc_info: object) -> None:
        self.close()


