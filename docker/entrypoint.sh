#!/bin/sh
set -eu
case "$1" in
web)
    /usr/local/bin/mkadmin                  # creates the admin on first start
    unset ADMIN_EMAIL ADMIN_PASSWORD
    exec apache2ctl -D FOREGROUND ;;
orderd)
    exec setpriv --reuid=www-data --regid=www-data --clear-groups /usr/local/bin/orderd ;;
*)
    exec "$@" ;;
esac
