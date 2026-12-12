#!/bin/sh
# Runs the tests against a separate, temporary copy of the store on port 8099.
# Your real store and its data are not touched.
set -eu
cd "$(dirname "$0")/.."
export PORT=8099 MYSQL_ROOT_PASSWORD=test-root DB_PASSWORD=test-db TZ=UTC DB_TIME_ZONE=+00:00
export ADMIN_EMAIL=admin@store.test ADMIN_PASSWORD=test-admin-password
export COMPOSE_PROJECT_NAME=store-test
trap 'docker compose down -v >/dev/null 2>&1' EXIT
docker compose up -d --build --wait >/dev/null 2>&1 || { docker compose logs --tail 50; exit 1; }
python3 -W ignore::ResourceWarning tests/test_store.py || { docker compose logs --tail 40 web orderd; exit 1; }
