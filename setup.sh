#!/bin/sh
# Creates .env with random passwords, then builds and starts the store.
set -eu
cd "$(dirname "$0")"

if [ ! -f .env ]; then
    secret() { od -An -N12 -tx1 /dev/urandom | tr -d ' \n'; }
    offset=$(date +%z)                       # e.g. +0530
    zone=$(readlink /etc/localtime 2>/dev/null | sed -n 's|.*zoneinfo/||p')
    umask 077
    cat > .env <<EOF
MYSQL_ROOT_PASSWORD=$(secret)
DB_PASSWORD=$(secret)
ADMIN_EMAIL=admin@store.test
ADMIN_PASSWORD=$(secret)
TZ=${zone:-UTC}
DB_TIME_ZONE=$(echo "$offset" | sed 's/\(...\)\(..\)/\1:\2/')
EOF
    echo "Created .env (your admin password is in there)."
fi

docker compose up -d --build --wait
echo "Store:       http://localhost:${PORT:-8080}"
echo "Admin login: see ADMIN_EMAIL and ADMIN_PASSWORD in .env"
