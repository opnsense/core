#!/usr/local/bin/python3

"""
    Copyright (c) 2024 Ad Schellevis <ad@opnsense.org>
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice,
     this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright
     notice, this list of conditions and the following disclaimer in the
     documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
    AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
    AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
    OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGE.

    --------------------------------------------------------------------------------------
    return all available dhgroups / curves
"""
import argparse
import os
import subprocess
import sys
import ujson


def openssl_output(env, *args):
    try:
        return subprocess.run(
            ['/usr/local/bin/openssl', *args],
            capture_output=True,
            text=True,
            env=env,
            check=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        print(getattr(error, 'stderr', None) or str(error), file=sys.stderr)
        return ''


def tls_groups(env, version):
    groups = openssl_output(env, 'list', version, '-tls-groups').strip().split(':')
    return [group for group in groups if group.isascii() and group.isalnum()]


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--with-versions', action='store_true', help='list TLS 1.3 groups with their minimum TLS version')
    args = parser.parse_args()

    # use opnsense.cnf template to avoid generic config constraints limiting options
    ossl_env = os.environ.copy()
    ossl_env['OPENSSL_CONF'] = '/usr/local/etc/ssl/opnsense.cnf'
    result = {}

    if args.with_versions:
        tls12 = set(tls_groups(ossl_env, '-tls1_2'))
        if tls12:
            for group in tls_groups(ossl_env, '-tls1_3'):
                result[group] = 'TLSv1.2' if group in tls12 else 'TLSv1.3'
        print(ujson.dumps(result))
        sys.exit(0)

    # dhgroup params can't be queried from openssl.
    for item in ['ffdhe2048', 'ffdhe3072', 'ffdhe4096', 'ffdhe6144', 'ffdhe8192', 'X25519', 'X448']:
        result[item] = item
    sp = subprocess.run(
        ['/usr/local/bin/openssl', 'ecparam', '-list_curves'],
        capture_output=True,
        text=True,
        env=ossl_env
    )
    for line in sp.stdout.split("\n"):
        if line.startswith('  '):
            tmp = line.strip().split(':')[0].strip()
            result[tmp] = tmp
    print (ujson.dumps(result))
