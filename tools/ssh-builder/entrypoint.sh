#!/bin/bash
set -euo pipefail
umask 077

# The source tree is mounted, but host Python tools and the client key stay hidden.
if [[ "$(findmnt -n -o FSTYPE --mountpoint /project/.tools)" != tmpfs ]]; then
    echo 'Refusing startup: /project/.tools must be masked with tmpfs.' >&2
    exit 1
fi
if [[ -e /project/.tools/ssh-builder ]]; then
    echo 'Refusing startup: host SSH state is visible in the source mount.' >&2
    exit 1
fi

ssh-keygen -l -f /run/batdog-client/client_ed25519.pub >/dev/null
install -m 644 /run/batdog-client/client_ed25519.pub /etc/ssh/batdog/authorized_keys
chmod 700 /var/lib/batdog-ssh
if [[ ! -f /var/lib/batdog-ssh/ssh_host_ed25519_key ]]; then
    ssh-keygen -q -t ed25519 -N '' -f /var/lib/batdog-ssh/ssh_host_ed25519_key
fi
chmod 600 /var/lib/batdog-ssh/ssh_host_ed25519_key
mkdir -p /run/sshd
/usr/sbin/sshd -t -f /etc/ssh/sshd_config
exec /usr/sbin/sshd -D -e -f /etc/ssh/sshd_config
