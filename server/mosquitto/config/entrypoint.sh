#!/bin/sh
# Builds the password file and ACL from environment variables, then starts Mosquitto.
#   DEVICE_USERS      space-separated "device_id:password" pairs; a device may only use smartbin/<device_id>/#
#   NODERED_USER/PASSWORD   the server side (Node-RED), full access to smartbin/#
set -e
umask 077

PASSWD=/mosquitto/data/passwd
ACL=/mosquitto/data/acl

: "${NODERED_USER:?NODERED_USER is not set}"
: "${NODERED_PASSWORD:?NODERED_PASSWORD is not set}"
: "${DEVICE_USERS:?DEVICE_USERS is not set (e.g. bin01:secret)}"

rm -f "$PASSWD"
touch "$PASSWD"
mosquitto_passwd -b "$PASSWD" "$NODERED_USER" "$NODERED_PASSWORD"

{
  echo "user $NODERED_USER"
  echo "topic readwrite smartbin/#"
  echo
} > "$ACL"

for pair in $DEVICE_USERS; do
  user="${pair%%:*}"
  pass="${pair#*:}"
  mosquitto_passwd -b "$PASSWD" "$user" "$pass"
  {
    echo "user $user"
    echo "topic readwrite smartbin/$user/#"
    echo
  } >> "$ACL"
done

chown mosquitto:mosquitto "$PASSWD" "$ACL"
chmod 0700 "$PASSWD" "$ACL"

exec /usr/sbin/mosquitto -c /mosquitto/config/mosquitto.conf
