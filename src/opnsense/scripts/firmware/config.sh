#!/bin/sh

# Copyright (C) 2024-2026 Franco Fichtner <franco@opnsense.org>
# All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice,
#    this list of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
# INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
# AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
# AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
# OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
# SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
# INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
# CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
# ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
# POSSIBILITY OF SUCH DAMAGE.

# source of common configuration related subroutines and variables

LOGFILE="/var/cache/opnsense-update/.update.log"
LOCKFILE=${LOCKFILE:-/tmp/pkg_upgrade.progress}
BASEDIR="/usr/local/opnsense/scripts/firmware"
LICENSEDIR="/usr/local/share/licenses"
PIPEFILE="/tmp/pkg_upgrade.pipe"
FLOCK="/usr/local/bin/flock"
SELF=$(basename ${0%.sh})
PKG="/usr/local/sbin/pkg"
TEE="/usr/bin/tee -a"
PRODUCT="OPNsense"

# accepted commands for launcher.sh
COMMANDS="
bogons
changelog
check
cleanup
connection
details
health
install
lock
feed
query
reboot
reinstall
remove
resync
security
sync
unlock
update
upgrade
"

# print the header for a firmware action to the output log
output_request()
{
	: > ${LOCKFILE}

	rm -f ${PIPEFILE}
	mkfifo ${PIPEFILE}

	echo ""***GOT REQUEST TO ${1}***"" >> ${LOCKFILE}
	echo "Currently running $(opnsense-version) at $(date)" >> ${LOCKFILE}
}

# print text to the output log
output_txt()
{
	local OPT OPTIND=1 DO_OPT= DO_OUT=

	while getopts no: OPT; do
		case ${OPT} in
		n)
			DO_OPT="-n"
			;;
		o)
			DO_OUT=${OPTARG}
			;;
		*)
			# ignore unknown
			;;
		esac
	done

	shift $((OPTIND - 1))

	echo ${DO_OPT} "${1}" | ${TEE} ${LOCKFILE} ${DO_OUT}
}

# print command run to the output log
output_cmd()
{
	local OPT OPTIND=1 DO_CMD= DO_OUT=

	while getopts o: OPT; do
		case ${OPT} in
		o)
			DO_OUT=${OPTARG}
			;;
		*)
			# ignore unknown
			;;
		esac
	done

	shift $((OPTIND - 1))

	for ARG in "${@}"; do
		# transform first to trap replacements
		ARG="$(echo "${ARG}")"

		# single quote will not execute for safety
		if [ -z "${ARG##*"'"*}" ]; then
			output_txt "firmware: safety violation in argument during ${REQUEST}"
			return 1
		fi

		# append safely to argument in single quotes
		DO_CMD="${DO_CMD} '${ARG}'"
	done

	# pipe needed for grabbing the command return value
	${TEE} ${LOCKFILE} ${DO_OUT} < ${PIPEFILE} &

	# also capture stderr in this case
	eval "(${DO_CMD}) 2>&1" > ${PIPEFILE}
}

# print done marker to the output log
output_done()
{
	KEEP_LOG=${1}

	echo '***DONE***' >> ${LOCKFILE}

	if  [ -n "${KEEP_LOG}" ]; then
		cp ${LOCKFILE} ${LOGFILE}
	fi

	exit 0
}

# print reboot marker to the output log
output_reboot()
{
	KEEP_LOG=${1}

	echo '***REBOOT***' >> ${LOCKFILE}

	if  [ -n "${KEEP_LOG}" ]; then
		cp ${LOCKFILE} ${LOGFILE}
	fi

	sleep 5
	/usr/local/etc/rc.reboot
}

create_snapshot()
{
	if ! df -Tt zfs / > /dev/null 2>&1; then
		output_txt "Automatic snapshot skipped: unsupported root filesystem."
		return 0
	fi

	SNAPSHOT_VERSION=$(opnsense-version -v | LC_ALL=C tr -cd 'A-Za-z0-9._-')
	SNAPSHOT_NAME="auto-${SNAPSHOT_VERSION:-unknown}-$(date +%Y%m%d%H%M%S)"

	output_txt -n "Creating automatic snapshot '${SNAPSHOT_NAME}', please wait... "
	if ! output_cmd bectl create -- "${SNAPSHOT_NAME}"; then
		output_txt "Automatic snapshot creation failed; aborting. Resolve the error or disable the automatic snapshot setting and try again."
		return 1
	fi

	output_txt "done"
}

# if output is requested clear file and set new request right away
if [ -n "${REQUEST}" ]; then
	output_request "${REQUEST}"
fi

# get the remote annotation of set update or the normal fallback version
update_remote()
{
	local VERSION=$(${PKG} rquery -Ur "${PRODUCT}" '%v' opnsense-update 2> /dev/null)
	local ANNOTATED=$(${PKG} rquery -Ur "${PRODUCT}" '%At %Av' opnsense-update 2> /dev/null | \
	    awk -v tag="product_${1}" '$1 == tag { print $2 }')

	echo ${ANNOTATED:-${VERSION%%_*}}
}

# check if a package given is an update candidate on the remote
update_candidate()
{
	local OPT OPTIND=1 DO_PRINT= DO_FORCE=

	while getopts fp OPT; do
		case ${OPT} in
		f)
			DO_FORCE="-f"
			;;
		p)
			DO_PRINT="-p"
			;;
		*)
			# ignore unknown
			;;
		esac
	done

	shift $((OPTIND - 1))

	local RQUERY=$(${PKG} rquery -Ur "${PRODUCT}" %v ${1} 2> /dev/null)
	local LQUERY=0

	[ -z "${DO_FORCE}" ] && LQUERY=$(${PKG} query %v ${1} 2> /dev/null)

	if [ -n "${LQUERY}" -a -n "${RQUERY}" ] &&
	    [ "$(${PKG} version -t "${LQUERY}" "${RQUERY}")" = "<" ]; then
		if [ -n "${DO_PRINT}" ]; then
			echo ${RQUERY}
		fi

		return 0
	fi

	return 1
}

# initialize environment to operate in
env_init()
{
	if [ -z "${CONFIGD_ENV}" ]; then
		local LINE

		while IFS= read -r LINE; do
			case "${LINE}" in
			PWD=*) ;;
			*=*) command export -- "${LINE}" ;;
			esac
		done <<-EOF
		$(configctl configd environment)
		EOF
	fi

	if [ -n "$(opnsense-update -Y)" -o -e /var/run/development ]; then
		if [ -n "${REQUEST}" ]; then
			output_txt "Strict TLS 1.3 and CRL checking is enabled."
		fi

		# business mirror compliance requires
		# disabling the use of TLS below 1.3
		export SSL_NO_TLS1="yes"
		export SSL_NO_TLS1_1="yes"
		export SSL_NO_TLS1_2="yes"

		# refresh CRL files for libfetch consumption...
		HOSTS=$(/usr/local/opnsense/scripts/firmware/hostnames.sh)
		if /usr/local/opnsense/scripts/system/update-crl-fetch.py \
		    ${HOSTS} forum.opnsense.org vuxml.freebsd.org; then
			/usr/local/opnsense/scripts/system/certctl.py rehash
		fi

		# ...and then tell libfetch to verify from trust store
		export SSL_CA_CERT_PATH="/etc/ssl/certs"
		export SSL_CRL_OPTIONAL="yes"
		export SSL_CRL_VERIFY="yes"
	fi
}

for COMMAND in ${COMMANDS}; do
	if [ "${SELF}" = ${COMMAND} ]; then
		env_init
		break;
	fi
done
