---
title: Rotating logs with a systemd timer · Ops Scratchpad
description: Replace a cron job with a timer unit and get logging and missed-run catch-up for free.
---

# Rotating logs with a systemd timer

February 11, 2026 · 3 min

### Table of Contents

Cron works, but a timer unit logs every run to the journal and can catch up on runs missed while the machine was off.[1](#fn:1)

## The service

```ini
1[Service]
2Type=oneshot
3ExecStart=/usr/sbin/logrotate /etc/logrotate.conf
```

## The timer

Set `Persistent=true` so a missed run happens at the next boot.

---

1. See the manual page for systemd.timer. [↩︎](#fnref:1)
- [systemd](/tags/systemd/)
