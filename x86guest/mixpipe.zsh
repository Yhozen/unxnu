#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# x86_64 | arm64 | x86_64 in one pipeline (the host's `seq 1 20000 | grep 7 | sha256sum` is 12e7ce86...)
print -P "%F{244}busybox-x86_64 seq 1 20000 | /bin/busybox grep 7 | busybox-x86_64 sha256sum%f"
busybox-x86_64 seq 1 20000 | /bin/busybox grep 7 | busybox-x86_64 sha256sum
