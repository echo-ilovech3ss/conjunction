#!/bin/bash
# Greenboot required health check: ensure the login screen starts after an update.
# Conservative by design: skips non-graphical boots so SSH/rescue sessions never
# trigger an unwanted rollback.
set -euo pipefail

if [ "$(systemctl get-default 2>/dev/null || true)" != "graphical.target" ]; then
  exit 0
fi

# Wait up to 3 minutes for the display manager to come up (slow HDDs, first boot).
DEADLINE=$((SECONDS + 180))
while [ "${SECONDS}" -lt "${DEADLINE}" ]; do
  STATE="$(systemctl is-active display-manager.service 2>/dev/null || true)"
  if [ "${STATE}" = "active" ]; then
    BEFORE="$(systemctl show -p NRestarts --value display-manager.service 2>/dev/null || echo 0)"
    sleep 10
    AFTER_STATE="$(systemctl is-active display-manager.service 2>/dev/null || true)"
    AFTER="$(systemctl show -p NRestarts --value display-manager.service 2>/dev/null || echo 0)"
    if [ "${AFTER_STATE}" = "active" ] && [ "${BEFORE}" = "${AFTER}" ]; then
      exit 0
    fi
  fi
  sleep 2
done

echo "display-manager.service failed to stay active after update" >&2
exit 1
