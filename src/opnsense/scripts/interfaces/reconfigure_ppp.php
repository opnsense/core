#!/usr/local/bin/php
<?php

/*
 * Copyright (C) 2026 Deciso B.V.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

require_once("interfaces.inc");
require_once("system.inc");
require_once("config.inc");
require_once("util.inc");

function ppp_carp_defer($interface)
{
    if (empty(config_read_array('hasync', false)['disconnectppps'])) {
        return false;
    }

    $ports = interface_ppps_hardware(get_real_interface($interface));

    /* XXX this ignores MLPPP but also reduces complexity */
    if (count($ports) != 1) {
        return false;
    }

    $carp = legacy_interface_details($ports[0])['carp'] ?? [];
    if (!empty($carp)) {
        return !in_array('MASTER', array_column($carp, 'status'));
    }

    /* the parent interface may not be configured yet, so ask the configuration */
    foreach (config_read_array('virtualip', 'vip', false) as $vip) {
        if (($vip['mode'] ?? '') == 'carp' && get_real_interface($vip['interface']) == $ports[0]) {
            return true;
        }
    }

    return false;
}

exit_on_bootup();

# XXX at the moment the reconfiguration is for one device only
$interface = $argv[1] ?? '';

interfaces_merge_pending();

if (!interface_ppps_bound($interface)) {
    exit(0);
}

if (ppp_carp_defer($interface)) {
    log_msg("PPP start skipped on '{$interface}', no parent device is CARP MASTER");
    exit(1);
}

exit(_interface_ppps_configure($interface) ? 0 : 1);
