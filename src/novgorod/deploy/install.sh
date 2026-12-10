#!/bin/sh
# Installs or updates a Novgorod board with PostgreSQL and native HTTPS
# at https://<your host>/board/. Ubuntu or Debian; run it
# as the user who owns the USSR checkout (it asks sudo for the system parts):
#
#     sh src/novgorod/deploy/install.sh
#
# Safe to run again: it pulls the branch, rebuilds, keeps the database and
# its password, and restarts the service.
#
# Settings (environment variables):
#   BRANCH=main             git branch to run ("" leaves the checkout alone)
#   PREFIX=/board           the path on the web server
#   DOMAIN=example.org      public TLS hostname (defaults to the Certbot name)
#   CERT_NAME=example.org   name under /etc/letsencrypt/live
#   HOST=0.0.0.0 PORT=443   HTTPS listener (8443 with NO_SYSTEMD=1)
#   DATA=$HOME/novgorod-data   boards.txt and images
#   DB_NAME=novgorod DB_USER=novgorod
#   NO_SYSTEMD=1            do not install the service (containers, tests)
set -eu

REPO=$(cd "$(dirname "$0")/../../.." && pwd)
BRANCH=${BRANCH-main}
PREFIX=${PREFIX:-/board}
HOST=${HOST:-0.0.0.0}
if [ "${NO_SYSTEMD:-}" = 1 ]; then
    PORT=${PORT:-8443}
else
    PORT=${PORT:-443}
fi
DATA=${DATA:-$HOME/novgorod-data}
DB_NAME=${DB_NAME:-novgorod}
DB_USER=${DB_USER:-novgorod}
RUN_USER=$(id -un)
case "$DATA" in
    /*) ;;
    *) DATA=$PWD/$DATA ;;
esac
CONF_DIR=$HOME/.novgorod
ENV_FILE=$CONF_DIR/db.env

say() { printf '\n== %s\n' "$*"; }
fail() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }

if [ "$HOST" != '*' ]; then
    printf '%s\n' "$HOST" | awk -F. '
        NR != 1 || NF != 4 { exit 1 }
        { for (i = 1; i <= NF; i++) if ($i !~ /^(0|[1-9][0-9]?[0-9]?)$/ || $i > 255) exit 1 }
    ' || fail "HOST must be an IPv4 address"
fi
case "$PORT" in
    ''|*[!0-9]*) fail "PORT must be a number from 1 to 65535" ;;
esac
[ "$PORT" -ge 1 ] && [ "$PORT" -le 65535 ] || fail "PORT must be from 1 to 65535"
case "$PREFIX" in
    /*/) fail "PREFIX must not end with / (e.g. /board)" ;;
    *[!a-zA-Z0-9_/-]*) fail "PREFIX contains an invalid character" ;;
    /?*) ;;
    *) fail "PREFIX must start with / (e.g. /board)" ;;
esac
[ "${#PREFIX}" -le 64 ] || fail "PREFIX must be at most 64 characters"
[ "$(id -u)" -ne 0 ] || fail "run this as the user who owns $REPO, not as root"
[ -f "$REPO/src/novgorod/novgorod.su" ] || fail "no Novgorod in $REPO"

say "packages"
sudo apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
    build-essential flex bison pkg-config libssl-dev ca-certificates \
    postgresql postgresql-client openssl curl git >/dev/null

say "source ($REPO)"
cd "$REPO"
if [ -n "$BRANCH" ] && [ -d .git ]; then
    git fetch --quiet origin "$BRANCH"
    if [ "$(git rev-parse --abbrev-ref HEAD)" != "$BRANCH" ]; then
        git checkout --quiet "$BRANCH" 2>/dev/null ||
            git checkout --quiet -b "$BRANCH" "origin/$BRANCH"
    fi
    git merge --quiet --ff-only "origin/$BRANCH"
    git log --oneline -1
fi

say "build"
make -f ussr-ubuntu.mk -j"$(nproc)" RYAZAN_REQUIRE_TLS=1 ussr >/dev/null
export USSR_KIEV=
mkdir -p build/novgorod
round_build=$(mktemp -d build/novgorod/.round.XXXXXX)
trap 'rm -rf "$round_build"' EXIT
trap 'exit 1' HUP INT TERM
for module in ukraine ryazan novgorod dubna omsk; do
    printf '$define ROUND_LINK 1\n$include "../../../src/%s/%s.su"\n' "$module" "$module" > "$round_build/$module.su"
    ./ussr -c "$round_build/$module.su" "$round_build/$module.ru"
done
cp src/novgorod/deploy/round.su "$round_build/"
./ussr --link "$round_build/round.su"
[ "$(./ussr -e 'tls_backend(b): print(_): b')" = openssl ] ||
    fail "ROUND requires the OpenSSL TLS backend"
for suite in dubna novgorod; do
    ./ussr "tests/${suite}_test.su" > "$round_build/test.log"
    if grep '^FAIL' "$round_build/test.log"; then
        fail "$suite tests failed on this build"
    fi
    count=$(grep -c '^PASS' "$round_build/test.log") || fail "$suite tests reported no results"
    echo "$count $suite checks passed"
done

say "Certbot certificate"
CERT_NAME=${CERT_NAME:-${DOMAIN:-}}
if [ -z "$CERT_NAME" ]; then
    lineages=$(sudo find /etc/letsencrypt/live -mindepth 2 -maxdepth 2 -name fullchain.pem -printf '%h\n') ||
        fail "no Certbot certificate directory at /etc/letsencrypt/live"
    case "$lineages" in
        ''|*'
'*) fail "set DOMAIN and, if needed, CERT_NAME to select a Certbot certificate" ;;
        *) CERT_NAME=${lineages##*/} ;;
    esac
fi
DOMAIN=${DOMAIN:-$CERT_NAME}
case "$CERT_NAME" in
    .|..|*[!a-zA-Z0-9_.-]*) fail "invalid CERT_NAME" ;;
esac
case "$DOMAIN" in
    ''|-*|*[!a-zA-Z0-9.-]*) fail "invalid DOMAIN" ;;
esac
LINEAGE=/etc/letsencrypt/live/$CERT_NAME
CERT=$LINEAGE/fullchain.pem
KEY=$LINEAGE/privkey.pem
sudo test -s "$CERT" && sudo test -s "$KEY" ||
    fail "expected fullchain.pem and privkey.pem in $LINEAGE"
cert_pub=$(sudo openssl x509 -in "$CERT" -noout -pubkey -checkend 0) || fail "invalid or expired certificate $CERT"
key_pub=$(sudo openssl pkey -in "$KEY" -pubout) || fail "cannot read private key $KEY"
# x509 also prints the expiration check result, so compare the PEM block.
cert_pub=$(printf '%s\n' "$cert_pub" | sed -n '/BEGIN PUBLIC KEY/,/END PUBLIC KEY/p')
[ "$cert_pub" = "$key_pub" ] || fail "certificate and key do not match"
sudo openssl x509 -in "$CERT" -noout -checkhost "$DOMAIN" | grep -q 'does match certificate' ||
    fail "certificate $CERT does not cover $DOMAIN"

say "PostgreSQL"
if ! sudo -u postgres psql -qtAc 'select 1' >/dev/null 2>&1; then
    # containers have no init system: start the cluster by hand
    sudo pg_ctlcluster "$(ls /etc/postgresql | sort -V | tail -1)" main start
fi
mkdir -p "$CONF_DIR"
chmod 700 "$CONF_DIR"
postgres_psql() { sudo -u postgres psql -X -v ON_ERROR_STOP=1 "$@"; }
saved_password=
if [ -f "$ENV_FILE" ]; then
    saved_password=$(sed -n 's/^PGPASSWORD=//p' "$ENV_FILE")
fi
DB_PASSWORD=${saved_password:-${PGPASSWORD:-}}
save_password() (
    umask 077
    env_tmp=$(mktemp "$CONF_DIR/.db.env.XXXXXX")
    trap 'rm -f "$env_tmp"' EXIT
    if [ -f "$ENV_FILE" ]; then
        awk '!/^PGPASSWORD=/' "$ENV_FILE" > "$env_tmp"
    fi
    printf 'PGPASSWORD=%s\n' "$DB_PASSWORD" >> "$env_tmp"
    mv "$env_tmp" "$ENV_FILE"
)
role_exists=$(postgres_psql -qtA -v role="$DB_USER" <<'SQL'
select 1 from pg_roles where rolname = :'role';
SQL
)
if [ -n "$role_exists" ] && [ -z "$DB_PASSWORD" ]; then
    fail "role $DB_USER exists; supply its password in $ENV_FILE or through PGPASSWORD for a first install"
fi
if [ -z "$DB_PASSWORD" ]; then
    DB_PASSWORD=$(od -An -N24 -tx1 /dev/urandom | tr -d ' \n')
fi
case "$DB_PASSWORD" in
    *'
'*) fail "the database password must be on one line" ;;
esac
if [ -z "$role_exists" ]; then
    # Keep the generated password before the first CREATE so interrupted installs can retry.
    if [ -z "$saved_password" ]; then
        save_password
        saved_password=$DB_PASSWORD
    fi
    sql_password=$(printf '%s' "$DB_PASSWORD" | sed "s/'/''/g")
    {
        printf "set standard_conforming_strings = on;\n"
        printf "select format('create role %%I with login password %%L', :'role', '%s')\n" "$sql_password"
        printf '%s\n' "where not exists (select from pg_roles where rolname = :'role')" '\gexec'
    } | postgres_psql -q -v role="$DB_USER" >/dev/null
fi
database_exists=$(postgres_psql -qtA -v db="$DB_NAME" <<'SQL'
select 1 from pg_database where datname = :'db';
SQL
)
if [ -z "$database_exists" ]; then
    sudo -u postgres createdb --owner="$DB_USER" -- "$DB_NAME"
fi
PGPASSWORD=$DB_PASSWORD psql -X -w -h 127.0.0.1 -p 5432 -U "$DB_USER" -d "$DB_NAME" -qtAc 'select current_user' >/dev/null ||
    fail "cannot log in as $DB_USER (use the existing password in $ENV_FILE, or PGPASSWORD for a first install)"
if [ -z "$saved_password" ]; then
    save_password
fi
if ! grep -q '^NOVGOROD_BAN_KEY=.' "$ENV_FILE"; then
    BAN_KEY=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
    printf 'NOVGOROD_BAN_KEY=%s\n' "$BAN_KEY" >> "$ENV_FILE"
fi
chmod 600 "$ENV_FILE"
echo "database $DB_NAME, role $DB_USER, credentials in $ENV_FILE"

mkdir -p "$DATA"
# Quote conninfo values for both libpq and Dubna.
conn_value() { printf '%s' "$1" | sed "s/[\\\\']/\\\\&/g"; }
CONNINFO="host=127.0.0.1 port=5432 dbname='$(conn_value "$DB_NAME")' user='$(conn_value "$DB_USER")' sslmode=disable"
PROGRAM=$REPO/build/novgorod/ROUND.ru
mv "$round_build/ROUND.ru" "$PROGRAM"
set -- /bin/sh "$REPO/src/novgorod/deploy/round-start.sh" "$ENV_FILE" "$REPO/ussr" "$PROGRAM" --host "$HOST" --port "$PORT" --hsts \
    --prefix "$PREFIX" --data "$DATA" --db "$CONNINFO"

if [ "${NO_SYSTEMD:-}" != 1 ]; then
    say "service round"
    # ExecStart uses literal arguments, except for the template's %d credential directory.
    systemd_escape() { printf '%s' "$1" | sed 's/%/%%/g'; }
    systemd_arg() { printf '"%s"' "$(systemd_escape "$1" | sed 's/[\"]/\\&/g')"; }
    sed_value() { printf '%s' "$1" | sed 's/[\&#]/\\&/g'; }
    COMMAND=
    for arg; do
        COMMAND="${COMMAND}${COMMAND:+ }$(systemd_arg "$arg")"
    done
    sed -e "s#@USER@#$(sed_value "$RUN_USER")#g" \
        -e "s#@REPO@#$(sed_value "$(systemd_escape "$REPO")")#g" \
        -e "s#@COMMAND@#$(sed_value "$COMMAND")#g" \
        -e "s#@LINEAGE@#$(sed_value "$LINEAGE")#g" \
        "$REPO/src/novgorod/deploy/round.service" > "$round_build/round.service"
    sudo install -m 0644 "$round_build/round.service" /etc/systemd/system/round.service
    sudo systemctl daemon-reload
    # The first install also retires the former loopback board service.
    if [ "$(systemctl show -p LoadState --value novgorod.service)" = loaded ]; then
        sudo systemctl disable --now novgorod.service
    fi
    if [ "$(systemctl show -p LoadState --value apache2.service)" = loaded ]; then
        sudo systemctl disable --now apache2.service
    fi
    sudo systemctl enable --quiet round.service
    sudo systemctl restart round.service
    sudo install -d -m 0755 /etc/letsencrypt/renewal-hooks/deploy
    cat > "$round_build/round-restart" <<EOF
#!/bin/sh
if [ "\${RENEWED_LINEAGE:-}" = "$LINEAGE" ]; then
    systemctl try-restart round.service
fi
EOF
    sudo install -m 0755 "$round_build/round-restart" /etc/letsencrypt/renewal-hooks/deploy/round-restart
else
    say "starting ROUND in the background (NO_SYSTEMD=1)"
    sudo install -m 0600 -o "$RUN_USER" "$CERT" "$CONF_DIR/fullchain.pem"
    sudo install -m 0600 -o "$RUN_USER" "$KEY" "$CONF_DIR/privkey.pem"
    if [ -x /etc/init.d/apache2 ]; then
        sudo service apache2 stop
    fi
    nohup "$@" --cert "$CONF_DIR/fullchain.pem" --secret "$CONF_DIR/privkey.pem" > "$DATA/round.log" 2>&1 &
fi

case "$HOST" in
    0.0.0.0|'*') CHECK_HOST=127.0.0.1 ;;
    *) CHECK_HOST=$HOST ;;
esac
curl -fsS --noproxy '*' --connect-timeout 2 --max-time 15 --retry 5 --retry-connrefused \
    --resolve "$DOMAIN:$PORT:$CHECK_HOST" -o /dev/null "https://$DOMAIN:$PORT$PREFIX/" ||
    fail "ROUND HTTPS check failed (see journalctl -u round or $DATA/round.log)"

say "done"
URL_PORT=:${PORT}
[ "$PORT" != 443 ] || URL_PORT=
echo "Board: https://$DOMAIN$URL_PORT$PREFIX/"
echo "Logs:  journalctl -u round -f (or $DATA/round.log with NO_SYSTEMD=1)"
echo "Update later: sh $REPO/src/novgorod/deploy/install.sh"
