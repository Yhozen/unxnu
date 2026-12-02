#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# clear(1) for the guest: home + erase display (ncurses tput is not in the rootfs)
print -n "\e[H\e[2J\e[3J"
