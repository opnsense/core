# Copyright (c) 2025-2026 Franco Fichtner <franco@opnsense.org>
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
#
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
# ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
# FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
# OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
# HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
# LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
# OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
# SUCH DAMAGE.

ARGS=	diff feed mfc mlog plog slog tag vim
VIM!=	which vim || which vi || echo false

# handle argument expansion for required targets
.for TARGET in ${.TARGETS}
_TARGET=		${TARGET:C/\-.*//}
.if ${_TARGET} != ${TARGET}
.for ARGUMENT in ${ARGS}
.if ${_TARGET} == ${ARGUMENT}
${_TARGET}_ARGS+=	${TARGET:C/^[^\-]*(\-|\$)//:S/,/ /g}
${TARGET}: ${_TARGET}
.endif
.endfor
${_TARGET}_ARG=		${${_TARGET}_ARGS:[0]}
.endif
.endfor

# prime the pager search for direct n/N browsing using an appropriate pattern
GIT_DIFF=	GIT_PAGER="less -p '$$(printf '\013')^---'" ${GIT} diff --stat -p
GIT_LOG=	GIT_PAGER="less -p '$$(printf '\013')^commit'" ${GIT} log --stat -p

GIT_PENDING=	{ ${GIT} log --format=%B ${CORE_MAIN}..${CORE_STABLE} | \
	    sed -n 's/^(cherry picked from commit \([0-9a-f]*\))$$/x \1/p'; \
	    ${GIT} rev-list --right-only --cherry-pick --no-merges \
	    ${CORE_STABLE}...${CORE_MAIN} "$$@"; } | \
	    awk '$$1 == "x" { picked[$$2] = 1; next } !($$1 in picked)'

.for TARGET in diff mlog plog slog wiff
${TARGET}_ARGS?=	${.CURDIR}
.endfor

ensure-stable:
	@if ! ${GIT} show-ref --verify --quiet refs/heads/${CORE_STABLE}; then \
		${GIT} update-ref refs/heads/${CORE_STABLE} refs/remotes/origin/${CORE_STABLE}; \
		${GIT} config branch.${CORE_STABLE}.merge refs/heads/${CORE_STABLE}; \
		${GIT} config branch.${CORE_STABLE}.remote origin; \
	fi

.if exists(${.CURDIR}/Private)
GIT_PRIVATE=	':!Private/'
.endif

diff: ensure-stable
	@if [ "$$(${GIT} tag -l | grep -cx '${diff_ARGS:[1]}')" = "1" ]; then \
		${GIT_DIFF} ${diff_ARGS:[1]} ${GIT_PRIVATE}; \
	else \
		${GIT_DIFF} ${CORE_STABLE} ${diff_ARGS} ${GIT_PRIVATE}; \
	fi

wiff: ensure-stable
	@if [ "$$(${GIT} tag -l | grep -cx '${wiff_ARGS:[1]}')" = "1" ]; then \
		${GIT_DIFF} -w ${wiff_ARGS:[1]} ${GIT_PRIVATE}; \
	else \
		${GIT_DIFF} -w ${CORE_STABLE} ${wiff_ARGS} ${GIT_PRIVATE}; \
	fi

tag: ensure-stable
	@${GIT} tag -a -m "stable release" "${tag_ARGS:[1]}" ${CORE_STABLE}

feed: ensure-stable
	@FEED="${feed_ARGS:[1]}"; \
	    if [ -z "$${FEED}" ]; then FEED=$$(${GITVERSION} ${CORE_STABLE} | awk '{print $$1}'); fi; \
	    ${GIT_LOG} --reverse ${CORE_STABLE}...$${FEED}~1 ${.CURDIR}

MFC_PATHS:=	# blank
.for MFC in ${mfc_ARGS}
.if exists(${MFC})
MFC_PATHS+=	${MFC}
.endif
.endfor

mfc: ensure-stable
.for MFC in ${mfc_ARGS}
.if !exists(${MFC})
	@${GIT} checkout ${CORE_STABLE}
	@if ! ${GIT} cherry-pick -x ${MFC} && \
	    ! (${GIT} rev-parse --verify -q CHERRY_PICK_HEAD >/dev/null && \
	        ${GIT} diff --quiet && ${GIT} diff --cached --quiet && \
	        ${GIT} cherry-pick --skip); then \
		${GIT} cherry-pick --abort; \
		${GIT} checkout ${CORE_MAIN}; \
		exit 1; \
	fi
	@${GIT} checkout ${CORE_MAIN}
.endif
.endfor
.if !empty(MFC_PATHS)
	@set -- --topo-order --reverse -- ${MFC_PATHS}; \
	    set -- $$(${GIT_PENDING}); \
	    if [ "$$#" -gt 0 ]; then \
		${MAKE} mfc mfc_ARGS="$$*" || exit 1; \
		if [ "$$#" -gt 1 ]; then ${MAKE} rebase; fi; \
	    fi
.endif

stable:
	@${GIT} checkout ${CORE_STABLE}

${CORE_MAINS}:
	@${GIT} checkout ${CORE_MAIN}

rebase:
	@${GIT} checkout ${CORE_STABLE}
	@${GIT} rebase -i || ${GIT} rebase --abort
	@${GIT} checkout ${CORE_MAIN}

reset:
	@${GIT} checkout ${CORE_STABLE}
	@${GIT} reset --hard HEAD~1
	@${GIT} checkout ${CORE_MAIN}

mlog:
	@${GIT_LOG} ${CORE_MAIN} ${mlog_ARGS}

slog: ensure-stable
	@${GIT_LOG} ${CORE_STABLE} ${slog_ARGS}

plog: ensure-stable
	@set -- -- ${plog_ARGS}; \
	    set -- $$(${GIT_PENDING}); \
	    if [ "$$#" -gt 0 ]; then \
		${GIT_LOG} --no-walk=unsorted "$$@" -- ${plog_ARGS}; \
	    fi

TO_PULL:=	# blank
.if "${CORE_STABLE}" == "stable/${CORE_ABI}"
.for __CORE_ABI in ${CORE_ABIS}
TO_PULL+=	stable/${__CORE_ABI}
.endfor
.else
TO_PULL+=	${CORE_STABLE}
.endif

pull:
.for _TO_PULL in ${TO_PULL}
	@${GIT} checkout ${_TO_PULL}
	@${GIT} pull
.endfor
	@${GIT} checkout ${CORE_MAIN}

push:
	@${GIT} checkout ${CORE_STABLE}
	@${GIT} push
	@${GIT} checkout ${CORE_MAIN}

merge: ${CORE_MAIN}
	@${GIT} fetch ${CORE_UPSTREAM}
	@${GIT} merge ${CORE_UPSTREAM}/${CORE_MAIN}

checkout:
.for DIR in ${.CURDIR}/src
.if exists(${DIR})
	@${GIT} reset -q ${.CURDIR}/src && \
	    ${GIT} checkout -f ${.CURDIR}/src && \
	    ${GIT} clean -xdqf ${.CURDIR}/src
.endif
.endfor

vim:
.for DIR in ${.CURDIR}/src
.if exists(${DIR})
	@FOUND="$$(find -s ${.CURDIR}/src -type f -iname "*$$(basename '${vim_ARG}')*")"; \
        if [ -n "$${FOUND}" -a "$$(dirname '${vim_ARG}')" != "." ]; then \
		FOUND="$$(echo "$${FOUND}" | grep -iF "$$(dirname '${vim_ARG}')")"; \
	fi; \
	if [ -n "$${FOUND}" ]; then \
		MATCH="$$(echo "$${FOUND}" | grep -i "/$$(basename '${vim_ARG}')$$" || true)"; \
		if [ -n "$${MATCH}" ]; then \
			FOUND="$${MATCH}"; \
		fi; \
		if [ "$$(echo "$${FOUND}" | wc -l | awk '{ print $$1 }')" = "1" ]; then \
			${VIM} "$${FOUND}"; \
			${PHPBIN} -l "$${FOUND}"; \
		else \
			echo "Found multiple files to open:"; \
			echo "$${FOUND}"; \
		fi; \
	else \
		echo "Could not find file to open: ${vim_ARG}"; \
	fi
.endif
.endfor
