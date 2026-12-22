#!/bin/sh
# "Restart into <other system>" (installed as /usr/bin/conj-reboot-to). Polkit lets the
# person at the PC run this without a password; conj-dualboot only accepts entries it
# recognises as other installed systems.
exec /usr/bin/conj-dualboot reboot-to "${1:?boot entry}"
