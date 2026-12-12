<?php

/*
 * Copyright (C) 2015-2026 Franco Fichtner <franco@opnsense.org>
 * Copyright (C) 2004-2008 Scott Ullrich <sullrich@gmail.com>
 * Copyright (C) 2008-2009 Ermal Luçi
 * Copyright (C) 2005 Espen Johansen
 * Copyright (C) 2003-2004 Manuel Kasper <mk@neon1.net>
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

require_once("interfaces.lib.inc");

function return_hex_ipv4($ipv4)
{
    if (!is_ipaddrv4($ipv4)) {
        return false;
    }

    /* we need the hex form of the interface IPv4 address */
    $ip4arr = explode(".", $ipv4);
    return (sprintf("%02x%02x%02x%02x", $ip4arr[0], $ip4arr[1], $ip4arr[2], $ip4arr[3]));
}

function convert_ipv6_to_128bit($ipv6)
{
    if (!is_ipaddrv6($ipv6)) {
        return false;
    }

    $ip6prefix = Net_IPv6::uncompress($ipv6);
    $ip6arr = explode(":", $ip6prefix);
    /* binary presentation of the prefix for all 128 bits. */
    $ip6prefixbin = "";
    foreach ($ip6arr as $element) {
        $ip6prefixbin .= sprintf("%016b", hexdec($element));
    }
    return $ip6prefixbin;
}

function convert_128bit_to_ipv6($ip6bin)
{
    if (strlen($ip6bin) != 128) {
        return false;
    }

    $ip6arr = [];
    $ip6binarr = str_split($ip6bin, 16);
    foreach ($ip6binarr as $binpart) {
        $ip6arr[] = dechex(bindec($binpart));
    }
    $ip6addr = Net_IPv6::compress(implode(":", $ip6arr));

    return $ip6addr;
}

function does_interface_exist($interface, $flag = 'all')
{
    return !empty($interface) && in_array($interface, legacy_interface_listget($flag));
}

function _interfaces_loopback_configure($unused_but_required = null)
{
    legacy_interface_setaddress('lo0', '127.0.0.1/8', 4);
    legacy_interface_setaddress('lo0', '::1/128', 6);
    interfaces_vips_configure('lo0', null, false);
    legacy_interface_flags('lo0', 'up');
}

function interfaces_loopback_configure($verbose = false)
{
    service_log('Configuring loopback interface...', $verbose);

    _interfaces_loopback_configure();

    service_log("done.\n", $verbose);
}

function interfaces_vlan_priorities()
{
    $priorities = [];

    $priorities['1'] = gettext('Background (1, lowest)');
    $priorities['0'] = gettext('Best Effort (0, default)');
    $priorities['2'] = gettext('Excellent Effort (2)');
    $priorities['3'] = gettext('Critical Applications (3)');
    $priorities['4'] = gettext('Video (4)');
    $priorities['5'] = gettext('Voice (5)');
    $priorities['6'] = gettext('Internetwork Control (6)');
    $priorities['7'] = gettext('Network Control (7, highest)');

    return $priorities;
}

function interfaces_vlan_match($device)
{
    return str_starts_with($device, 'vlan') || /* new style VLAN prefix */
        str_starts_with($device, 'qinq') || /* new style QINQ prefix */
        strstr($device, '_vlan'); /* legacy style VLAN infix */
}

function interfaces_vlan_configure($device)
{
    $vlans = config_read_array('vlans', 'vlan', false);
    $all_parents = [];

    if (!count($vlans)) {
        return;
    }

    /*
     * Requested VLAN protocol: when the VLAN has vlans as
     * children, the 802.1ad (QinQ) proto should be used.
     */
    foreach ($vlans as $vlan) {
        if (!in_array($vlan['vlanif'], $all_parents)) {
            if (!isset($all_parents[$vlan['if']])) {
                $all_parents[$vlan['if']] = 0;
            }
            $all_parents[$vlan['if']]++;
        }
    }

    foreach ($vlans as $vlan) {
        if ($vlan['vlanif'] == $device) {
            /* XXX if we migrate this we don't have to deal with it anymore */
            if (empty($vlan['proto'])) {
                $vlan['proto'] = empty($all_parents[$vlan['vlanif']]) ? '802.1q' : '802.1ad';
            }

            _interfaces_vlan_configure($vlan);
        }
    }
}

function _interfaces_vlan_configure($vlan)
{
    legacy_interface_flags($vlan['if'], 'up'); /* XXX overreach? */

    /* destroy is a safety precaution, when configuring via api or gui this function should only be called on new vlans */
    legacy_interface_destroy($vlan['vlanif']);
    legacy_interface_create('vlan', $vlan['vlanif']);

    legacy_vlan_tag($vlan['vlanif'], $vlan['if'], $vlan['tag'], $vlan['pcp'], $vlan['proto']);

    legacy_interface_flags($vlan['vlanif'], 'up');
}

function interfaces_wlan_clone($device)
{
    foreach (config_read_array('wireless', 'clone', false) as $clone) {
        if ($device == $clone['cloneif']) {
            return _interfaces_wlan_clone($clone['cloneif'], $clone);
        }
    }

    return null;
}

function interfaces_bridge_configure($device)
{
    foreach (config_read_array('bridges', 'bridged', false) as $bridge) {
        if ($bridge['bridgeif'] == $device) {
            return _interfaces_bridge_configure($bridge);
        }
    }

    return null;
}

function _interfaces_bridge_configure($bridge, $ifconfig_details = null)
{
    $bridgeif = $bridge['bridgeif'];

    if (empty($ifconfig_details)) {
        $ifconfig_details = legacy_interfaces_details();
    }
    $this_if = !empty($ifconfig_details[$bridgeif]) ? $ifconfig_details[$bridgeif] : [];

    if (empty($ifconfig_details[$bridgeif]) && empty(legacy_interface_create('bridge', $bridgeif))) {
        /* not found, unable to create. errors are logged inside legacy_interface_create() */
        return null;
    }

    /* find all required members */
    $members = [];
    foreach (explode(',', $bridge['members'] ?? '') as $member) {
        $device = get_real_interface($member);
        if (empty($ifconfig_details[$device])) {
            log_msg("Device {$bridgeif} cannot attach non-existent member {$device}, skipping now.");
            continue;
        }
        $members[$member] = $device;
    }

    if (
        empty($this_if) || empty($this_if['nd6']) ||
        in_array('auto_linklocal', $this_if['nd6']['flags']) != !empty($bridge['linklocal'])
    ) {
        mwexecf('/sbin/ifconfig %s inet6 %sauto_linklocal', [$bridgeif, !empty($bridge['linklocal']) ? '' : '-']);
    }

    /* add member interfaces to bridge */
    $current_members = !empty($this_if['members']) ? $this_if['members'] : [];
    foreach ($members as $member => $device) {
        if (empty($current_members[$device])) {
            _interfaces_hardware($device, $ifconfig_details);
            legacy_interface_flags($device, 'up');
            legacy_bridge_member($bridgeif, $device);
        }
    }

    /* remove unassigned members */
    foreach (array_keys($current_members) as $device) {
        if (!in_array($device, $members)) {
            mwexecf('/sbin/ifconfig %s deletem %s', [$bridgeif, $device]);
        }
    }

    /* compare and apply requested flags tailored for bridge members */
    foreach (['stp', 'edge', 'autoedge', 'ptp', 'autoptp', 'static', 'private'] as $section) {
        $section_members = explode(',', $bridge[$section] ?? '');
        foreach ($members as $member => $device) {
            $flag = $section == 'static' ? 'sticky' : $section;
            if (
                str_starts_with($section, 'auto') && (
                !isset($current_members[$device]) ||
                in_array($flag, $current_members[$device]['flags']) == in_array($member, $section_members)
                )
            ) {
                /* in list equals off for tags starting with "auto" */
                mwexecf('/sbin/ifconfig %s %s %s', [
                    $bridgeif,
                    (in_array($member, $section_members) ? '-' : '') . $flag,
                    $device
                ]);
            } elseif (
                !str_starts_with($section, 'auto') && (
                !isset($current_members[$device]) ||
                in_array($flag, $current_members[$device]['flags']) != in_array($member, $section_members)
                )
            ) {
                mwexecf('/sbin/ifconfig %s %s %s', [
                    $bridgeif,
                    (!in_array($member, $section_members) ? '-' : '') . $flag,
                    $device
                ]);
            }
        }
    }

    /* SPAN ports require a different handling since they are not allowed to be part of a bridge */
    $span_device = $span_port = null;
    if (!empty($bridge['span'])) {
         $span_device = get_real_interface($bridge['span']);
         $span_port = $bridge['span'];

        if (!isset($current_members[$span_device]) || !in_array('span', $current_members[$span_device]['flags'])) {
            mwexecf('/sbin/ifconfig %s span %s', [$bridgeif, $span_device]);
        }
    }
    foreach ($current_members as $device => $info) {
        /* remove span port not configured: GUI only supports one but FreeBSD allows multiple */
        if (in_array('span', $info['flags']) && $device != $span_device) {
            mwexecf('/sbin/ifconfig %s -span %s', [$bridgeif, $device]);
        }
    }

    /* update changed bridge properties */
    foreach (['maxage', 'fwddelay', 'holdcnt', 'maxaddr', 'timeout', 'proto'] as $prop) {
        if (!empty($bridge[$prop]) && (empty($this_if[$prop]) ||  $this_if[$prop] != $bridge[$prop])) {
            mwexecf('/sbin/ifconfig %s %s %s', [$bridgeif, $prop, $bridge[$prop]]);
        }
    }

    if (empty($this_if['flags']) || !in_array('up', $this_if['flags'])) {
        legacy_interface_flags($bridgeif, 'up');
    }

    return $bridgeif;
}

function interfaces_lagg_configure($verbose = false)
{
    $laggs = config_read_array('laggs', 'lagg', false);
    if (empty($laggs)) {
        return;
    }

    service_log('Configuring LAGG interfaces...', $verbose);

    foreach ($laggs as $lagg) {
        _interfaces_lagg_configure($lagg);
    }

    service_log("done.\n", $verbose);
}

function _interfaces_lagg_configure($lagg)
{
    if (empty($lagg['members'])) {
        /* XXX really necessary? we would like our LAGG anyway */
        log_msg("No members found on {$lagg['laggif']}", LOG_WARNING);
        return;
    }

    $interface_stats = legacy_interfaces_details();
    $members = explode(',', $lagg['members']);
    if (!empty($lagg['primary_member'])) {
        /* place primary member as first member */
        $members = array_unique(array_merge([$lagg['primary_member']], $members));
    }

    if (empty($interface_stats[$lagg['laggif']])) {
        legacy_interface_create($lagg['laggif']);
    } else {
        // Already configured, detach child interfaces before attempting to configure.
        // Prevents vlans to loose parent.
        if (!empty($interface_stats[$lagg['laggif']]['laggport'])) {
            foreach (array_keys($interface_stats[$lagg['laggif']]['laggport']) as $laggport) {
                mwexecf('/sbin/ifconfig %s -laggport %s', [$lagg['laggif'], $laggport]);
            }
        }
    }

    // determine mtu value to use, either the provided one for the lagg or smallest of its children
    $mtu = null;
    if (!empty($lagg['mtu'])) {
        // mtu provided for lagg
        $mtu = $lagg['mtu'];
    } else {
        // min() mtu of children
        foreach ($members as $member) {
            if (!empty($interface_stats[$member]['mtu']) && ($mtu == null || $interface_stats[$member]['mtu'] < $mtu)) {
                $mtu = $interface_stats[$member]['mtu'];
            }
        }
    }

    foreach ($members as $member) {
        if (!empty($interface_stats[$member])) {
            /*
             * XXX A LAGG does not allow to set the MTU on its ports individually
             * so we would rather set the MTU on the LAGG after adding all ports.
             * Thus we should avoid runtime entanglement of MTU of ports to find
             * the smallest one since they already follow the LAGG setting despite
             * showing something else in ifconfig and defaulting to 1500 from the
             * LAGG side anyway.
             */
            legacy_interface_mtu($member, $mtu);
            _interfaces_hardware($member);
            legacy_interface_flags($member, 'up');
            mwexecf('/sbin/ifconfig %s laggport %s', [$lagg['laggif'], $member]);
        }
    }

    mwexecf('/sbin/ifconfig %s laggproto %s', [$lagg['laggif'], $lagg['proto']]);
    if (in_array($lagg['proto'], ['lacp', 'loadbalance'])) {
        foreach (['lacp_fast_timeout', 'use_flowid', 'lacp_strict'] as $attr) {
            $attr_proto = strpos($attr, 'lacp_') !== false ? 'lacp' : $lagg['proto'];
            if (isset($lagg[$attr]) && $attr_proto == $lagg['proto']) {
                mwexecf('/sbin/ifconfig %s %s%s', [$lagg['laggif'], empty($lagg[$attr]) ? '-' : '', $attr]);
            }
        }
        $configured_hash = !empty($lagg['lagghash']) ? $lagg['lagghash'] : 'l2,l3,l4';
        mwexecf('/sbin/ifconfig %s lagghash %s', [$lagg['laggif'], $configured_hash]);
    }

    legacy_interface_flags($lagg['laggif'], 'up');
}

function interfaces_gre_configure($device)
{
    foreach (config_read_array('gres', 'gre', false) as $gre) {
        if ($gre['greif'] == $device) {
            return _interfaces_gre_configure($gre);
        }
    }

    return null;
}

function _interfaces_gre_configure($gre)
{
    if (!does_interface_exist($gre['greif'])) {
        /* Only create when not already there */
        legacy_interface_create($gre['greif']);
    }

    $family = is_ipaddrv4($gre['remote-addr']) ? 'inet' : 'inet6';
    if (!empty($gre['ipaddr'])) {
        /* MVC splits content into if and ipaddr fields, legacy input stores the address in "if",
           in which case get_interface_* will return an address when offered */
        $local_addr = $gre['ipaddr'];
    } elseif ($family == 'inet') {
        $local_addr = get_interface_ip($gre['if']);
    } else {
        $local_addr = get_interface_ipv6($gre['if'], null, is_linklocal($gre['remote-addr']) ? 'scoped' : 'routed');
    }

    /* ensured device is there, but do not configure unless system is ready */
    if (empty($local_addr)) {
        log_msg("Device {$gre['greif']} missing required local address, skipping now.");
        return null;
    }

    $remote_addr = $gre['remote-addr'] . (strpos($local_addr, '%') === false ? '' : '%' . explode('%', $local_addr)[1]);

    mwexecf('/sbin/ifconfig %s %s tunnel %s %s', [$gre['greif'], $family, $local_addr, $remote_addr]);

    if (is_ipaddrv6($gre['tunnel-local-addr']) || is_ipaddrv6($gre['tunnel-remote-addr'])) {
        /* check if destination is local to source and if not we need the traditional point-to-point setup */
        if ($gre['tunnel-remote-net'] != '128' && ip_in_subnet($gre['tunnel-remote-addr'], "{$gre['tunnel-local-addr']}/{$gre['tunnel-remote-net']}")) {
            mwexecf('/sbin/ifconfig %s inet6 %s prefixlen %s', [
                $gre['greif'],
                $gre['tunnel-local-addr'],
                $gre['tunnel-remote-net'],
            ]);
        } else {
            mwexecf('/sbin/ifconfig %s inet6 %s %s prefixlen 128', [
                $gre['greif'],
                $gre['tunnel-local-addr'],
                $gre['tunnel-remote-addr'],
            ]);
        }
    } else {
        mwexecf('/sbin/ifconfig %s inet6 ifdisabled', [$gre['greif']]);
        mwexecf('/sbin/ifconfig %s %s %s netmask %s', [
            $gre['greif'],
            $gre['tunnel-local-addr'],
            $gre['tunnel-remote-addr'],
            gen_subnet_mask($gre['tunnel-remote-net']),
        ]);
    }

    legacy_interface_flags($gre['greif'], 'up');

    /* XXX: write XXX_router file */
    mwexecf('/usr/local/sbin/ifctl -i %s -%s -rd -a %s', [
        $gre['greif'],
        is_ipaddrv4($gre['tunnel-remote-addr']) ? '4' : '6',
        $gre['tunnel-remote-addr'],
    ]);

    return $gre['greif'];
}

function interfaces_gif_configure($device)
{
    foreach (config_read_array('gifs', 'gif', false) as $gif) {
        if ($gif['gifif'] == $device) {
            return _interfaces_gif_configure($gif);
        }
    }

    return null;
}

function _interfaces_gif_configure($gif)
{
    if (!does_interface_exist($gif['gifif'])) {
        /* Only create when not already there */
        legacy_interface_create($gif['gifif']);
    }

    $interface = !empty($gif['if']) ? explode('_vip', $gif['if'])[0] : null;
    $family = is_ipaddrv4($gif['remote-addr']) ? 'inet' : 'inet6';
    /* XXX: remove routing part in 24.7 */
    $remote_gw = null;
    if (!empty($interface)) {
        $remote_gw = (new \OPNsense\Routing\Gateways())->getInterfaceGateway($interface, $family);
        if ($family == 'inet6' && is_linklocal($remote_gw) && strpos($remote_gw, '%') === false) {
            $remote_gw .= '%' . get_real_interface($interface, 'inet6');
        }
    }

    if ($family == 'inet') {
        $local_addr = get_interface_ip(!empty($gif['ipaddr']) ? $gif['ipaddr'] : $gif['if']);
    } else {
        if (is_linklocal($gif['remote-addr'])) {
            $local_addr = get_interface_ipv6(!empty($gif['ipaddr']) ? $gif['ipaddr'] : $gif['if'], null, 'scoped');
        } else {
            $local_addr = get_interface_ipv6(!empty($gif['ipaddr']) ? $gif['ipaddr'] : $gif['if'], null, 'routed');
        }
    }

    /* ensured device is there, but do not configure unless system is ready */
    if (empty($local_addr)) {
        log_msg("Device {$gif['gifif']} missing required local address, skipping now.");
        return null;
    }

    $remote_addr = $gif['remote-addr'] . (strpos($local_addr, '%') === false ? '' : '%' . explode('%', $local_addr)[1]);

    mwexecf('/sbin/ifconfig %s %s tunnel %s %s', [$gif['gifif'], $family, $local_addr, $remote_addr]);

    if (is_ipaddrv6($gif['tunnel-local-addr']) || is_ipaddrv6($gif['tunnel-remote-addr'])) {
        /* check if destination is local to source and if not we need the traditional point-to-point setup */
        if ($gif['tunnel-remote-net'] != '128' && ip_in_subnet($gif['tunnel-remote-addr'], "{$gif['tunnel-local-addr']}/{$gif['tunnel-remote-net']}")) {
            mwexecf('/sbin/ifconfig %s inet6 %s prefixlen %s', [
                $gif['gifif'],
                $gif['tunnel-local-addr'],
                $gif['tunnel-remote-net'],
            ]);
        } else {
            mwexecf('/sbin/ifconfig %s inet6 %s %s prefixlen 128', [
                $gif['gifif'],
                $gif['tunnel-local-addr'],
                $gif['tunnel-remote-addr'],
            ]);
        }
    } else {
        mwexecf('/sbin/ifconfig %s inet6 ifdisabled', [$gif['gifif']]);
        mwexecf('/sbin/ifconfig %s %s %s netmask %s', [
            $gif['gifif'],
            $gif['tunnel-local-addr'],
            $gif['tunnel-remote-addr'],
            gen_subnet_mask($gif['tunnel-remote-net']),
        ]);
    }

    $flags = (empty($gif['link1']) ? '-' : '') . 'link1 ' .
        (empty($gif['link2']) ? '-' : '') . 'link2 ' .
        (empty($gif['noclamp']) ? '-' : '') . 'noclamp';
    legacy_interface_flags($gif['gifif'], $flags);

    legacy_interface_flags($gif['gifif'], 'up');

    /* XXX: remove below routing block in 24.7 */
    if (!empty($remote_gw)) {
        system_host_route($remote_addr, $remote_gw);
    }

    /* XXX: write XXX_router file */
    mwexecf('/usr/local/sbin/ifctl -i %s -%s -rd -a %s', [
        $gif['gifif'],
        is_ipaddrv4($gif['tunnel-remote-addr']) ? '4' : '6',
        $gif['tunnel-remote-addr'],
    ]);

    return $gif['gifif'];
}

/**
 * configure interface hardware settings
 * @param string $device network device
 */
function _interfaces_hardware($device, $intf_details = null)
{
    if (
        interfaces_vlan_match($device) || str_starts_with($device, 'lo') ||
        str_starts_with($device, 'vxlan') || str_starts_with($device, 'ipsec')
    ) {
        /* skip checksumming  */
        return;
    }

    if ($intf_details !== null) {
        $intf_details = $intf_details[$device];
    } else {
        $intf_details = legacy_interface_details($device);
    }

    /* make a copy of the current global configuration to adjust below */
    $hwsettings = config_read_array('OPNsense', 'Interfaces', 'settings', false);

    /* interface overwrites */
    foreach (config_read_array('interfaces', false) as $iface => $ifconf) {
        if (!empty($ifconf['if']) && $ifconf['if'] == $device) {
            if (!empty($ifconf['hw_settings_overwrite'])) {
                foreach ($hwsettings as $key => $value) {
                    /* XXX per-if hw overwrites still expect isset(), so always set a value. */
                    if (!isset($ifconf[$key])) {
                        /* XXX note that this also sets non-boolean $hwsettings fields to 0, but these aren't used here. */
                        $hwsettings[$key] = '0';
                    } else {
                        /* XXX this also accounts for disablevlanhwfilter options 0/1/2 */
                        $hwsettings[$key] = $ifconf[$key];
                    }
                }
            }
            break;
        }
    }

    if (!empty($intf_details)) {
        // get current settings
        $csum_set = in_array('rxcsum', $intf_details['options']) || in_array('txcsum', $intf_details['options']);
        $csumv6_set = in_array('rxcsum_ipv6', $intf_details['options']) || in_array('txcsum_ipv6', $intf_details['options']);
        $tso_set = in_array('tso4', $intf_details['options']) || in_array('tso6', $intf_details['options']);
        $lro_set = in_array('lro', $intf_details['options']);

        // hardware checksum offloading offloading
        if (!empty($hwsettings['disablechecksumoffloading']) && $csum_set) {
            legacy_interface_flags($device, '-txcsum -rxcsum', false);
        } elseif (empty($hwsettings['disablechecksumoffloading']) && !$csum_set) {
            legacy_interface_flags($device, 'txcsum rxcsum', false);
        }
        if (!empty($hwsettings['disablechecksumoffloading']) && $csumv6_set) {
            legacy_interface_flags($device, '-txcsum6 -rxcsum6', false);
        } elseif (empty($hwsettings['disablechecksumoffloading']) && !$csumv6_set) {
            legacy_interface_flags($device, 'txcsum6 rxcsum6', false);
        }

        // TCP segmentation offloading
        if (!empty($hwsettings['disablesegmentationoffloading']) && $tso_set) {
            legacy_interface_flags($device, '-tso', false);
        } elseif (empty($hwsettings['disablesegmentationoffloading']) && !$tso_set) {
            legacy_interface_flags($device, 'tso', false);
        }

        // large receive offload
        if (!empty($hwsettings['disablelargereceiveoffloading']) && $lro_set) {
            legacy_interface_flags($device, '-lro', false);
        } elseif (empty($hwsettings['disablelargereceiveoffloading']) && !$lro_set) {
            legacy_interface_flags($device, 'lro', false);
        }

        // disable/enable hardware VLAN tags, will be skipped when "Leave default" (option 2) is selected
        if ($hwsettings['disablevlanhwfilter'] != 2) {
            // probe already selected options
            $selected_opts = [];
            foreach ($intf_details['options'] as $opt) {
                if ($opt == 'vlan_hwtagging') {
                    $selected_opts[] = 'vlanhwtag';
                } else {
                    $selected_opts[] = str_replace('_', '', $opt);
                }
            }
            // set one tag at a time to avoid driver issues
            foreach (['vlanhwtag', 'vlanhwfilter', 'vlanhwtso', 'vlanhwcsum'] as $tag) {
                if (empty($hwsettings['disablevlanhwfilter']) && !in_array($tag, $selected_opts)) {
                    legacy_interface_flags($device, $tag);
                } elseif (!empty($hwsettings['disablevlanhwfilter']) && in_array($tag, $selected_opts)) {
                    legacy_interface_flags($device, '-' . $tag);
                }
            }
        }
    }
}

function interfaces_hardware($verbose = false)
{
    service_log('Configuring hardware interfaces...', $verbose);

    $intf_details = legacy_interfaces_details();

    foreach (array_keys(get_interface_list()) as $device) {
        _interfaces_hardware($device, $intf_details);
    }

    service_log("done.\n", $verbose);
}

function interfaces_dependencies($plugins_devices = null)
{
    $plugins_devices ??= plugins_devices();
    $assigned = [];
    $devices = [];

    $fill_data = function ($ifcfg) use (&$assigned) {
        $ret = ['uuid' => $ifcfg['uuid'], 'descr' => $ifcfg['descr']];

        /* XXX consider recursive parent devices (capped to 5 iterations) */
        $ret['devices'] = interface_parent_devices($ifcfg['if']);
        $ret['devices'][] = $ifcfg['if'];

        array_push($assigned, ...$ret['devices']);

        return $ret;
    };

    foreach ($plugins_devices as $device) {
        if (empty($device['function']) || empty($device['names'])) {
            continue;
        }
        foreach (array_keys($device['names']) as $name) {
            $devices[$name] = $device['function'];
        }
    }

    /*
     * Queues are set up to order interfaces according to their
     * dependencies / requirements of devices or other interfaces.
     * Some queues may overlap, but they are laid out in full to
     * make sure that the configuration flow is as clean as possible.
     * See individual notes in the queued handling below.
     */
    $queues = [
        'hardware' => [], /* hardware devices */
        'software' => [], /* software devices */
        'track6' => [], /* trackers without bridges */
        'bridge' => [], /* bridges that may be trackers, but not dhcp6c interfaces */
        'dhcp6c' => [], /* dhcp6c interfaces load last */
        'unassigned' => [], /* unassigned devices load last for historic reasons */
    ];

    $queues['software'][] = $fill_data(['descr' => '(loopback)', 'if' => 'lo0', 'uuid' => null]);
    $devices['lo0'] = '_interfaces_loopback_configure';

    foreach (legacy_config_get_interfaces(['enable' => true, 'virtual' => false]) as $ifcfg) {
        $is_dhcp6c = ($ifcfg['ipaddrv6'] ?? 'none') == 'dhcp6';
        /* XXX assigned bridges (with IP configuration) are going away in FreeBSD 16 */
        if (!$is_dhcp6c && str_starts_with($ifcfg['if'], 'bridge')) {
            $queues['bridge'][] = $fill_data($ifcfg);
            continue;
        } elseif ($is_dhcp6c) {
            $queues['dhcp6c'][] = $fill_data($ifcfg);
            continue;
        }

        $is_track6 = in_array($ifcfg['ipaddrv6'] ?? 'none', ['idassoc6', 'track6']);
        if ($is_track6) {
            $queues['track6'][] = $fill_data($ifcfg);
            continue;
        }

        /* check with plugged devices returned earlier */
        if (!empty($devices[$ifcfg['if']])) {
            $queues['software'][] = $fill_data($ifcfg);
            continue;
        }

        $queues['hardware'][] = $fill_data($ifcfg);
    }

    /* XXX unassigned device ordering could be wrong in edge cases */
    foreach (array_diff(array_keys($devices), $assigned) as $unassigned) {
        $queues['unassigned'][] = $fill_data(['descr' => '(unassigned)', 'if' => $unassigned, 'uuid' => null]);
    }

    return ['devices' => $devices, 'queues' => $queues];
}

function interfaces_configure($verbose = false)
{
    $plugins_devices = plugins_devices();

    $deps = interfaces_dependencies($plugins_devices);

    /*
     * The array points each pluggable device to its registration
     * function.  It is used to (re-)configure the attached devices,
     * but also to keep track of which devices have already been
     * configured so that we do not tear them down again.
     */
    $devices = $deps['devices'];

    interfaces_lagg_configure($verbose);

    foreach ($deps['queues'] as $list) {
        foreach ($list as $interface) {
            foreach ($interface['devices'] as $parent) {
                if (!empty($devices[$parent])) {
                    log_msg("Device {$parent} required by {$interface['descr']}({$interface['uuid']}), configuring now");
                    call_user_func_array($devices[$parent], [$parent]);
                    unset($devices[$parent]);
                }
            }

            if (!empty($interface['uuid'])) {
                foreach (interface_configure($verbose, $interface['uuid'], false, false, true, $plugins_devices) as $loaded) {
                    if (!empty($devices[$loaded])) {
                        log_msg("Device {$loaded} loaded by {$interface['descr']}({$interface['uuid']}), skipping now", LOG_INFO);
                        unset($devices[$loaded]);
                    }
                }
            }
        }
    }

    interfaces_pfsync_configure();
    interface_proxyarp_configure();
}

function interface_vip_bring_down($vip)
{
    $vipif = get_real_interface($vip['interface']);
    switch ($vip['mode']) {
        case 'proxyarp':
            killbypid("/var/run/choparp_{$vipif}.pid");
            break;
        case 'ipalias':
        case 'carp':
            if (does_interface_exist($vipif)) {
                legacy_interface_deladdress($vipif, $vip['subnet'], is_ipaddrv6($vip['subnet']) ? 6 : 4);
            }
            break;
        default:
            break;
    }
}

function interface_reset($interface, $ifacecfg = false, $suspend = false)
{
    $ifcfg = config_read_array('interfaces', $interface, false);
    $ppps = config_read_array('ppps', 'ppp', false);

    if (empty($ifcfg) || ($ifacecfg !== false && !is_array($ifacecfg))) {
        return;
    }

    /*
     * The function formerly known as interface_bring_down() is largely intact,
     * but its purpose was split between different use cases that it could not
     * handle correctly not being aware of the caller's requirements.  Now we
     * split between a suspend and reset mode in order to accommodate the need.
     */
    if ($ifacecfg === false) {
        $device = $ifcfg['if'];
        $realifv6 = get_real_interface($interface, 'inet6');
    } else {
        $device = reset($ifacecfg['devices']);
        $realifv6 = end($ifacecfg['devices']);
        $ifcfg = $ifacecfg['ifcfg'];
        $ppps = $ifacecfg['ppps'];
    }

    if (!$suspend) {
        foreach (config_read_array('virtualip', 'vip', false) as $vip) {
            if ($vip['interface'] == $interface) {
                interface_vip_bring_down($vip);
            }
        }
    }

    /* cache ifconfig now that VIPs are handled */
    $ifconfig_details = legacy_interfaces_details();

    $track6 = array_keys(link_interface_to_track6($interface));
    if (count($track6)) {
        /* bring down radvd and dhcp6 on these interfaces */
        plugins_configure('dhcp', false, ['inet6', $track6]);
    }

    switch ($ifcfg['ipaddrv6'] ?? 'none') {
        case 'slaac':
        case 'dhcp6':
            interface_dhcpv6_prepare($interface, $ifcfg, true);
            killbypid('/var/run/dhcp6c.pid', 'HUP');
            break;
        case 'idassoc6':
        case 'track6':
            if (!$suspend) {
                interface_track6_configure($interface, $ifcfg);
            }
            break;
        default:
            break;
    }

    if (!empty($ifcfg['ipaddrv6'])) {
        if (!$suspend) {
            interfaces_addresses_flush($realifv6, 6, $ifconfig_details);
        } elseif (!is_ipaddrv6($ifcfg['ipaddrv6']) && empty($ifcfg['track6-interface'])) {
            /* edge case: bring down a primary GUA, but not a link-local */
            list ($ip6) = _interfaces_primary_address6($interface, $ifconfig_details, false, false);
            if (!empty($ip6)) {
                mwexecf('/sbin/ifconfig %s inet6 %s delete', [$realifv6, $ip6]);
            }
        }
    }

    switch ($ifcfg['ipaddr'] ?? 'none') {
        case 'dhcp':
            killbypid("/var/run/dhclient.{$device}.pid");
            break;
        default:
            break;
    }

    if (!empty($ifcfg['ipaddr'])) {
        if (!$suspend) {
            interfaces_addresses_flush($device, 4, $ifconfig_details);
        } elseif (!is_ipaddrv4($ifcfg['ipaddr'])) {
            /* dhclient will not flush its address ever so do it here */
            list ($ip4) = interfaces_primary_address($interface, $ifconfig_details);
            if (!empty($ip4)) {
                mwexecf('/sbin/ifconfig %s delete %s', [$device, $ip4]);
            }
        }
    }

    /* XXX pluggable reset of deamon on top of this interface */
    interface_ppps_reset($interface, $suspend, $ifcfg, $ppps);
    interfaces_wlan_reset($device);

    /* clear stale state associated with this interface */
    mwexecf('/usr/local/sbin/ifctl -4c -i %s', $device);
    mwexecf('/usr/local/sbin/ifctl -6c -i %s', $realifv6);
}

function interface_suspend($interface)
{
    /*
     * Suspend uses a subset of interface_reset() to avoid
     * stripping all the static addresses already in use.
     * This helps to retain routes and gateway information
     * also relevant when reloading the packet filter for
     * e.g. NAT rules generation.
     */
    interface_reset($interface, false, true);
}

function interface_ppps_bound($interface, $family = null)
{
    $ifcfg = config_read_array('interfaces', $interface, false);
    $ppps = config_read_array('ppps', 'ppp', false);
    $bound = false;

    if (!interface_ppps_capable($ifcfg, $ppps)) {
        return $bound;
    }

    $ipv4_mode = false;
    $ipv6_mode = false;

    switch ($ifcfg['ipaddr'] ?? 'none') {
        case 'ppp':
        case 'pppoe':
        case 'l2tp':
            $ipv4_mode = true;
            break;
        default:
            break;
    }

    switch ($ifcfg['ipaddrv6'] ?? 'none') {
        case 'dhcp6':
        case 'pppoev6':
        case 'slaac':
            $ipv6_mode = true;
            break;
        default:
            break;
    }

    if ($family == 4) {
        /* use this to steer configuration based on newwanip event */
        $bound = $ipv4_mode;
    } elseif ($family == 6) {
        /* use this to steer configuration based on newwanipv6 event */
        $bound = !$ipv4_mode && $ipv6_mode;
    } else {
        /* use this to prevent doing any early setup in general */
        $bound = $ipv4_mode || $ipv6_mode;
    }

    return $bound;
}

function interface_ppps_capable($ifcfg, $ppps)
{
    if (empty($ifcfg) || empty($ppps)) {
        return false;
    }

    foreach ($ppps as $ppp) {
        if ($ifcfg['if'] == $ppp['if']) {
            /* we only test for PPP capability that needs mpd5 */
            return true;
        }
    }

    return false;
}

function interface_ppps_hardware($device)
{
    $devices = [];

    /* avoid returning a /dev parent by excluding 'ppp' prefix */
    if (str_starts_with($device, 'pppoe') || str_starts_with($device, 'l2tp')) {
        foreach (config_read_array('ppps', 'ppp', false) as $ppp) {
            if ($device == $ppp['if']) {
                foreach (explode(',', $ppp['ports']) as $port) {
                    /* XXX PPP stores ports as configured interfaces or devices */
                    $devices[] = get_real_interface($port);
                }
                break;
            }
        }
    }

    return $devices;
}

function interface_ppps_carp_master($ports)
{
    /*
     * Whether CARP considers this node the one to run a PPP link on: null when
     * CARP does not own the link, true when a parent device is MASTER and false
     * when the link must not run here.  A VIP that is configured but not up yet
     * counts as false, because being unable to tell is not a reason to start.
     */
    if (empty(config_read_array('hasync', false)['disconnectppps'])) {
        return null;
    }

    $owned = false;

    foreach ($ports as $port) {
        foreach (legacy_interface_details($port)['carp'] ?? [] as $carp) {
            if ($carp['status'] == 'MASTER') {
                return true;
            }
            $owned = true;
        }
    }

    if (!$owned) {
        /* the parent interface may not be configured yet, so ask the configuration */
        foreach (config_read_array('virtualip', 'vip', false) as $vip) {
            if (($vip['mode'] ?? '') == 'carp' && in_array(get_real_interface($vip['interface']), $ports)) {
                $owned = true;
                break;
            }
        }
    }

    return $owned ? false : null;
}

function interface_ppps_carp_configure($interface)
{
    /*
     * With "Disconnect dialup interfaces" a PPP link only starts where a
     * parent device is CARP MASTER.  Besides the CARP hook this covers the
     * starts that come without a transition: the deferred start after bootup,
     * a reconfigure and an interface apply.  Checking the live state instead
     * of the caller's view also keeps a MASTER event that arrives late after
     * a quick flap from dialing on what is the BACKUP by then.
     */
    $ports = interface_ppps_hardware(config_read_array('interfaces', $interface, false)['if'] ?? '');

    /* during bootup the start is deferred and checked here once bootup is done */
    if (!product::getInstance()->booting() && interface_ppps_carp_master($ports) === false) {
        log_msg("interface_ppps_configure() skipped for {$interface}, no parent device is CARP MASTER", LOG_NOTICE);
        return false;
    }

    if (!interface_ppps_configure($interface)) {
        return false;
    }

    /*
     * CARP may have moved on while the link was coming up.  A teardown that
     * arrived before mpd5 wrote its pid file could not stop it, so check once
     * more now that there is a pid file to act on.
     */
    if (interface_ppps_carp_master($ports) === false) {
        log_msg("interface_ppps_configure() stopping {$interface}, no parent device is CARP MASTER", LOG_NOTICE);
        interface_suspend($interface);
        return false;
    }

    return true;
}

function interface_ppps_reset($interface, $suspend, $ifcfg, $ppps)
{
    if (!interface_ppps_capable($ifcfg, $ppps)) {
        return;
    }

    foreach ($ppps as $ppp) {
        if ($ifcfg['if'] == $ppp['if']) {
            if (isset($ppp['ondemand']) && $suspend) {
                configdp_run('interface reconfigure', [$interface], true);
            } else {
                killbypid("/var/run/{$ppp['type']}_{$interface}.pid");
            }
            break;
        }
    }
}

function interfaces_device_wait($device, $message = null, $timeout = 20, $flag = 'up')
{
    $delay = 250; /* ms */

    $max = $timeout * (1000 / $delay);
    $i = 0;

    while ($i < $max) {
        usleep($delay * 1000);
        if (does_interface_exist($device, $flag)) {
            break;
        }
        $i++;
    }

    if ($i >= $max && $message !== null) {
        log_msg($message, LOG_WARNING);
    }
}

function interface_ppps_configure($interface)
{
    $ifcfg = config_read_array('interfaces', $interface, false);
    $ppps = config_read_array('ppps', 'ppp', false);

    if (!interface_ppps_capable($ifcfg, $ppps)) {
        return true;
    }

    if (!isset($ifcfg['enable'])) {
        log_msg("PPP {$ifcfg['if']} is not enabled but attempted start.", LOG_ERR);
        return false;
    }

    $ipv4_mode = $ipv6_mode = 'disable';

    switch ($ifcfg['ipaddr'] ?? 'none') {
        case 'ppp':
        case 'pppoe':
        case 'l2tp':
            $ipv4_mode = 'enable';
            break;
        default:
            break;
    }

    switch ($ifcfg['ipaddrv6'] ?? 'none') {
        case 'dhcp6':
        case 'pppoev6':
        case 'slaac':
            $ipv6_mode = 'enable';
            break;
        default:
            break;
    }

    if ($ipv4_mode != 'enable' && $ipv6_mode != 'enable') {
        log_msg("PPP {$ifcfg['if']} found no supported IP configuration mode.", LOG_ERR);
        return false;
    }

    $ppp = null;
    $idx = 0;

    foreach ($ppps as $i => $tmp) {
        if ($ifcfg['if'] == $tmp['if']) {
            $ppp = $tmp;
            $idx = $i;
            break;
        }
    }

    $ports = explode(',', $ppp['ports']);
    if ($ppp['type'] != "ppp") {
        foreach ($ports as $pid => $port) {
            $ports[$pid] = get_real_interface($port);
            if (empty($ports[$pid])) {
                log_msg("PPP {$ifcfg['if']} port {$port} resolves to empty device.", LOG_ERR);
                return false;
            }
        }
    }

    $localips = isset($ppp['localip']) ? explode(',', $ppp['localip']) : [];
    $gateways = isset($ppp['gateway']) ? explode(',', $ppp['gateway']) : [];
    $subnets = isset($ppp['subnet']) ? explode(',', $ppp['subnet']) : [];
    $mtus = !empty($ppp['mtu']) ? explode(',', $ppp['mtu']) : [];

    /*
     * XXX L2TP is slated for a revamp since it is misusing 'localip'
     *
     * We bring up the parent interface first because if DHCP or PPoE
     * is configured on the parent we need to obtain an address first
     * so we can write it in the mpd .conf file for L2TP configs.
     */
    foreach ($ports as $pid => $port) {
        switch ($ppp['type']) {
            case 'pppoe':
                legacy_interface_flags($port, 'up');
                break;
            case 'l2tp':
                /* configure interface */
                if (is_ipaddr($localips[$pid])) {
                    // Manually configure interface IP/subnet
                    legacy_interface_setaddress($port, "{$localips[$pid]}/{$subnets[$pid]}");
                    legacy_interface_flags($port, 'up');
                } elseif (empty($localips[$pid])) {
                    $localips[$pid] = get_interface_ip($port); // try to get the interface IP from the port
                }

                if (!is_ipaddr($localips[$pid])) {
                    log_msg("Could not get a Local IP address for L2TP link on {$port}. Using 0.0.0.0!", LOG_WARNING);
                    $localips[$pid] = '0.0.0.0';
                }
                if (!is_ipaddr($gateways[$pid])) {
                    log_msg("Could not get a Remote IP address for L2TP link on {$port}.", LOG_ERR);
                    return;
                }
                break;
            case 'ppp':
                if (!file_exists($port)) {
                    log_msg("Device {$port} does not exist. PPP link cannot start without the modem device.", LOG_ERR);
                    return false;
                }
                break;
            default:
                log_msg("Unknown {$ppp['type']} configured as PPP interface.", LOG_ERR);
                break;
        }
    }

    if (product::getInstance()->booting()) {
        log_msg("PPP start deferred during boot on '{$ifcfg['if']}'");
        file_put_contents('/tmp/pppconfigure_' . $interface, $interface);
        return false;
    }

    $mpdconf = <<<EOD
startup:
  # configure the console
  set console close
  # configure the web server
  set web close

default:
{$ppp['type']}client:
  create bundle static {$interface}
  set bundle {$ipv4_mode} ipcp
  set bundle {$ipv6_mode} ipv6cp
  set iface name {$ifcfg['if']}

EOD;

    if (isset($ppp['ondemand'])) {
        $mpdconf .= "  set iface enable on-demand\n";
    } else {
        $mpdconf .= "  set iface disable on-demand\n";
    }
    if (!isset($ppp['idletimeout'])) {
        $mpdconf .= "  set iface idle 0\n";
    } else {
        $mpdconf .= "  set iface idle {$ppp['idletimeout']}\n";
    }

    if (isset($ppp['ondemand'])) {
        $mpdconf .= "  set iface addrs 10.10.1.1 10.10.1.2\n";
    }

    if (isset($ppp['tcpmssfix'])) {
        $mpdconf .= "  set iface disable tcpmssfix\n";
    } else {
        $mpdconf .= "  set iface enable tcpmssfix\n";
    }

    $mpdconf .= "  set iface up-script /usr/local/opnsense/scripts/interfaces/ppp-linkup.sh\n";
    $mpdconf .= "  set iface down-script /usr/local/opnsense/scripts/interfaces/ppp-linkdown.sh\n";

    if ($ipv4_mode == 'enable') {
        $localip = '0.0.0.0';
        $localnet = '0';
        $remoteip = '0.0.0.0';
        $remotenet = '0';

        /* IPCP is the same for multi-link so this block only checks the global field and expects only a single value */
        if ($ppp['type'] == 'ppp') {
            $localip = is_ipaddr($ppp['localip']) ? $ppp['localip'] : $localip;
            /* "subnet" should have been used for localip, but it is dangerous since it defaulted to 31 */
            $remoteip = is_ipaddr($ppp['gateway']) ? $ppp['gateway'] : "10.64.64.{$idx}";
            /* "remotenet" was never available before, so do not use it until requested */
        } elseif ($ppp['type'] == 'pppoe') {
            if (is_ipaddr($ppp['localip'])) {
                $localnet = ctype_digit($ppp['subnet']) && $ppp['subnet'] >= 0 && $ppp['subnet'] <= 32 ? $ppp['subnet'] : $localnet;
                $localip = $ppp['localip'];
            }
            if (is_ipaddr($ppp['gateway'])) {
                $remotenet = ctype_digit($ppp['remotenet']) && $ppp['remotenet'] >= 0 && $ppp['remotenet'] <= 32 ? $ppp['remotenet'] : $remotenet;
                $remoteip = $ppp['gateway'];
            }
        }

        $mpdconf .= "  set ipcp ranges {$localip}/{$localnet} {$remoteip}/{$remotenet}\n";

        if (isset($ppp['vjcomp'])) {
            $mpdconf .= "  set ipcp no vjcomp\n";
        }

        $systemcfg = config_read_array('system', false);
        if (!empty($systemcfg['dnsallowoverride'])) {
            $mpdconf .= "  set ipcp enable req-pri-dns\n";
            $mpdconf .= "  set ipcp enable req-sec-dns\n";
        }
    }

    foreach ($ports as $pid => $port) {
        $mpdconf_arr = [];
        $port = get_real_interface($port);
        if ($ppp['type'] == "ppp") {
            $mpdconf_arr[] = "create link static {$interface}_link{$pid} modem";
        } else {
            $mpdconf_arr[] = "create link static {$interface}_link{$pid} {$ppp['type']}";
        }
        $mpdconf_arr[] = "set link action bundle {$interface}";
        if (count($ports) > 1) {
            $mpdconf_arr[] = "set link enable multilink";
        } else {
            $mpdconf_arr[] = "set link disable multilink";
        }
        $mpdconf_arr[] = "set link keep-alive 10 60";
        $mpdconf_arr[] = "set link max-redial 0";
        if (isset($ppp['shortseq'])) {
            $mpdconf_arr[] = "set link no shortseq";
        }
        if (isset($ppp['acfcomp'])) {
            $mpdconf_arr[] = "set link no acfcomp";
        }
        if (isset($ppp['protocomp'])) {
            $mpdconf_arr[] = "set link no protocomp";
        }
        $mpdconf_arr[] = "set link disable chap pap";
        $mpdconf_arr[] = "set link accept chap pap eap";
        $mpdconf_arr[] = "set link disable incoming";
        $bandwidths = !empty($ppp['bandwidth']) ? explode(',', $ppp['bandwidth']) : null;
        if (!empty($bandwidths[$pid])) {
            $mpdconf_arr[] = "set link bandwidth {$bandwidths[$pid]}";
        }

        if (empty($mtus[$pid])) {
            /* subtract default header when deriving from interface config (as shown there) */
            $mtus[$pid] = !empty($ifcfg['mtu']) ? intval($ifcfg['mtu']) - 8 : 1492;
        }
        if ($ppp['type'] == 'pppoe' && $mtus[$pid] > 1492) {
            $mpdconf_arr[] = "set pppoe max-payload " . $mtus[$pid];
        } else {
            $mpdconf_arr[] = "set link mtu " . $mtus[$pid];
        }
        $mrus = !empty($ppp['mru']) ? explode(',', $ppp['mru']) : null;
        if (!empty($mrus[$pid])) {
            $mpdconf_arr[] = "set link mru {$mrus[$pid]}";
        }
        $mrrus = !empty($ppp['mrru']) ? explode(',', $ppp['mrru']) : null;
        if (!empty($mrrus[$pid])) {
            $mpdconf_arr[] = "set link mrru {$mrrus[$pid]}";
        }

        if (empty($ppp['username']) && $ppp['type'] == "ppp") {
            $mpdconf_arr[] = "set auth authname \"user\"";
        } else {
            $mpdconf_arr[] = "set auth authname \"{$ppp['username']}\"";
        }
        if (empty($ppp['password']) && $ppp['type'] == "ppp") {
            $mpdconf_arr[] = "set auth password " .  base64_decode('none');
        } else {
            $mpdconf_arr[] = "set auth password " . base64_decode($ppp['password']);
        }

        if ($ppp['type'] == "ppp") {
            // ppp, modem connections
            $mpdconf_arr[] = "set modem device {$ppp['ports']}";
            $mpdconf_arr[] = "set modem script DialPeer";
            $mpdconf_arr[] = "set modem idle-script Ringback";
            $mpdconf_arr[] = "set modem watch -cd";
            $mpdconf_arr[] = "set modem var \$DialPrefix \"DT\"";
            $mpdconf_arr[] = "set modem var \$Telephone \"{$ppp['phone']}\"";
            if (isset($ppp['connect-timeout'])) {
                $mpdconf_arr[] = "set modem var \$ConnectTimeout \"{$ppp['connect-timeout']}\"";
            }
            if (isset($ppp['initstr'])) {
                $initstr = base64_decode($ppp['initstr']);
                $mpdconf_arr[] = "set modem var \$InitString \"{$initstr}\"";
            }
            if (isset($ppp['simpin'])) {
                $mpdconf_arr[] = "set modem var \$SimPin \"{$ppp['simpin']}\"";
                if (!empty($ppp['pin-wait'])) {
                    $mpdconf_arr[] = "set modem var \$PinWait \"{$ppp['pin-wait']}\"";
                } else {
                    $mpdconf_arr[] = "set modem var \$PinWait \"0\"";
                }
            }
            if (isset($ppp['apn'])) {
                $mpdconf_arr[] = "set modem var \$APN \"{$ppp['apn']}\"";
                if (empty($ppp['apnum'])) {
                    $mpdconf_arr[] = "set modem var \$APNum \"1\"";
                } else {
                    $mpdconf_arr[] = "set modem var \$APNum \"{$ppp['apnum']}\"";
                }
            }
        } elseif ($ppp['type'] == "pppoe") {
            $provider = $ppp['provider'] ?? '';
            $hostuniq = '';
            if (!empty($ppp['hostuniq'])) {
                $hostuniq = '0x' . strtolower(array_shift(unpack('H*', $ppp['hostuniq']))) . '|';
            }
            $mpdconf_arr[] = "set pppoe service \"{$hostuniq}{$provider}\"";
            $mpdconf_arr[] = "set pppoe iface {$port}";
        } elseif ($ppp['type'] == 'l2tp') {
            $mpdconf_arr[] = "set {$ppp['type']} self {$localips[$pid]}";
            $mpdconf_arr[] = "set {$ppp['type']} peer {$gateways[$pid]}";
        }

        foreach ($mpdconf_arr as $mpdconf_opt) {
            $mpdconf .= "  " . $mpdconf_opt . "\n";
        }

        $mpdconf .= "  open\n";
    }

    /* stop the service as a precaution */
    killbypid("/var/run/{$ppp['type']}_{$interface}.pid");

    /* mpd5 modem chat script expected in the same directory as the mpd_xxx.conf files */
    @copy('/usr/local/opnsense/scripts/interfaces/mpd.script', '/var/etc/mpd.script');

    /* write the configuration */
    @file_put_contents("/var/etc/mpd_{$interface}.conf", $mpdconf);

    /* clean up old lock files */
    foreach ($ports as $port) {
        @unlink('/var/spool/lock/LCK..' . basename($port));
    }

    /* precaution for post-start 'up' check */
    legacy_interface_flags($ifcfg['if'], 'down', false);

    /* fire up mpd */
    mwexecf(
        '/usr/local/sbin/mpd5 -b -d /var/etc -f %s -p %s -s ppp %s',
        ["mpd_{$interface}.conf", "/var/run/{$ppp['type']}_{$interface}.pid", "{$ppp['type']}client"]
    );

    /* appease netgraph by setting the correct node name */
    mwexecfb('/usr/local/opnsense/scripts/interfaces/ppp-rename.sh %s %s %s', [$interface, $ifcfg['if'], $ppp['type']]);

    /* wait for functional PPP device */
    interfaces_device_wait($ifcfg['if'], "interface_ppps_configure() waiting threshold exceeded - device {$ifcfg['if']} is still not up");

    switch ($ppp['type']) {
        case 'pppoe':
            /* automatically change MAC address if parent interface changes */
            $ng_name = preg_replace('/[.:]/', '_', $ports[0]) . ':';
            mwexecf('/usr/sbin/ngctl msg %s setautosrc 1', [$ng_name]);
            /* FALLTHROUGH */
        default:
            legacy_interface_mtu($ifcfg['if'], $mtus[0]);
            break;
    }

    return true;
}

function interfaces_pfsync_configure()
{
    global $config;

    if (!empty($config['hasync']['pfsyncinterface'])) {
        /*
         * We are just checking the actual attached interface here as get_real_interface()
         * was not dependable when the selected interface does not exist for any reason.
         *
         * What the current method tells us is that we are going to ignore whether this
         * interface is currently enabled or not.  To avoid breakage we will keep it so
         * although in reality disabling your pfsync interface should cause it to stop
         * syncing.
         */
        if (!empty($config['interfaces'][$config['hasync']['pfsyncinterface']]['if'])) {
            $syncdev = $config['interfaces'][$config['hasync']['pfsyncinterface']]['if'];
        }
    }

    if (!empty($syncdev)) {
        /* XXX work on receiving the interface details from above */
        $pfsync = legacy_interface_details('pfsync0');
        $want = [
            'syncdev' => $syncdev,
            'syncpeer' => '',
            'defer' => !empty($config['hasync']['pfsyncdefer']) ? 'on' : 'off'
        ];

        $ifcfrmt = ['/sbin/ifconfig pfsync0 syncdev %s'];
        $ifcargs = [$syncdev];

        if (!empty($config['hasync']['pfsyncpeerip']) && is_ipaddrv4($config['hasync']['pfsyncpeerip'])) {
            $ifcfrmt[] = 'syncpeer %s';
            $ifcargs[] = $config['hasync']['pfsyncpeerip'];
            $want['syncpeer'] = $config['hasync']['pfsyncpeerip'];
        } else {
            $ifcfrmt[] = '-syncpeer';
        }
        if (!empty($config['hasync']['pfsyncversion'])) {
            $ifcfrmt[] = 'version %s';
            $ifcargs[] = $config['hasync']['pfsyncversion'];
            $want['version'] = $config['hasync']['pfsyncversion'];
        }

        $ifcfrmt[] = !empty($config['hasync']['pfsyncdefer']) ? 'defer' : '-defer';
        $ifcfrmt[] = 'up';

        /* Reapplying unchanged sync settings triggers an unnecessary bulk update. */
        if (array_diff_assoc($want, $pfsync['pfsync'] ?? [])) {
            mwexecf($ifcfrmt, $ifcargs);
        }

        /*
         * Fix presumed replication issue when outgoing MTU
         * is smaller than what is set in pfsync0, also see
         * https://github.com/opnsense/core/commit/15acbad935
         *
         * Issuing an MTU change does not initiate a pfsync bulk.
         */
        $intf_stats = legacy_interface_details($syncdev);
        if (!empty($intf_stats['mtu']) && $intf_stats['mtu'] != ($pfsync['mtu'] ?? null)) {
            mwexecf('/sbin/ifconfig pfsync0 mtu %s', [$intf_stats['mtu']]);
        }
    } else {
        mwexecf('/sbin/ifconfig pfsync0 -syncdev -syncpeer down');
    }
}

function interface_proxyarp_configure($interface = '')
{
    $paa = [];

    /* kill any running choparp, on restart "all" */
    if (empty($interface)) {
        foreach (glob('/var/run/choparp_*.pid') as $pidfile) {
            killbypid($pidfile);
        }
    }

    /* group by interface */
    foreach (config_read_array('virtualip', 'vip', false) as $vipent) {
        if ($vipent['mode'] === 'proxyarp') {
            if (empty($interface) || $interface == $vipent['interface']) {
                if (empty($paa[$vipent['interface']])) {
                    $paa[$vipent['interface']] = [];
                }
                $paa[$vipent['interface']][] = $vipent;
            }
        }
    }

    foreach ($paa as $paif => $paents) {
        $paaifip = get_interface_ip($paif);
        if (!is_ipaddr($paaifip)) {
            continue;
        }
        $vipif = get_real_interface($paif);
        $pid_filename = "/var/run/choparp_{$vipif}.pid";
        $frmt = ['/usr/local/sbin/choparp -p %s %s auto'];
        $args = [$pid_filename, $vipif];
        foreach ($paents as $paent) {
            $args[] = "{$paent['subnet']}/{$paent['subnet_bits']}";
            $frmt[] = '%s';
        }
        if (!empty($interface)) {
            killbypid($pid_filename);
        }
        mwexecfb($frmt, $args);
    }
}

function interfaces_vips_configure($interface, $family = null, $reload = true)
{
    $proxyarp = false;
    $pfsync = false;
    $dad = false;

    foreach (config_read_array('virtualip', 'vip', false) as $vip) {
        if ($vip['interface'] != $interface) {
            continue;
        }

        $inet6 = strpos($vip['subnet'], ':') !== false;

        if (($family === 4 && $inet6) || ($family === 6 && !$inet6)) {
            continue;
        }

        /* XXX trigger DAD only through rc.newwanipv6 explicit call for now */
        $dad = $dad || ($inet6 && $family === 6);

        switch ($vip['mode']) {
            case 'proxyarp':
                $proxyarp = true;
                break;
            case 'ipalias':
                interface_ipalias_configure($vip);
                break;
            case 'carp':
                interface_carp_configure($vip);
                $pfsync = true;
                break;
        }
    }

    if ($pfsync && $reload) {
        interfaces_pfsync_configure();
    }

    if ($proxyarp && $reload) {
        interface_proxyarp_configure();
    }

    if ($dad) {
        waitfordad();
    }
}

function interface_ipalias_configure($vip)
{
    global $config;

    if ($vip['mode'] != 'ipalias') {
        return;
    }

    if ($vip['interface'] != 'lo0' && !isset($config['interfaces'][$vip['interface']]['enable'])) {
        return;
    }

    $ifcfrmt = ['/sbin/ifconfig %s %s %s/%s alias'];
    $ifcargs = [];

    if (is_ipaddrv6($vip['subnet'])) {
        $ifcargs[] = get_real_interface($vip['interface'], 'inet6');
        $ifcargs[] = 'inet6';
    } else {
        $ifcargs[] = get_real_interface($vip['interface'], 'inet');
        $ifcargs[] = 'inet';
    }

    $ifcargs[] = $vip['subnet'];
    $ifcargs[] = $vip['subnet_bits'];

    if (!empty($vip['gateway'])) {
        $ifcargs[] = $vip['gateway'];
        $ifcfrmt[] = '%s';
    }

    if (!empty($vip['vhid'])) {
        $ifcargs[] = $vip['vhid'];
        $ifcfrmt[] = 'vhid %s';
    }

    mwexecf($ifcfrmt, $ifcargs);
}

function interface_carp_configure($vip)
{
    if ($vip['mode'] != 'carp') {
        return;
    }

    /* when CARP is temporary disabled do not try to configure on any interface up events */
    if (get_single_sysctl('net.inet.carp.allow') == '0') {
        return;
    }

    $device = get_real_interface($vip['interface']);

    $ifcfrmt = ['/sbin/ifconfig %s vhid %s advskew %s'];
    $ifcargs = [$device, $vip['vhid'], $vip['advskew']];

    if (!empty($vip['advbase'])) {
        $ifcargs[] = $vip['advbase'];
        $ifcfrmt[] = 'advbase %s';
    }

    if ($vip['password'] != '') {
        /* XXX password processing looks like an ancient workaround and likely not needed */
        $ifcargs[] = addslashes(str_replace(' ', '', $vip['password']));
        $ifcfrmt[] = 'pass %s';
    }

    mwexecf($ifcfrmt, $ifcargs);

    $ifcfrmt = ['/sbin/ifconfig %s'];
    $ifcargs = [$device];

    if (is_ipaddrv4($vip['subnet'])) {
        $ifcfrmt[] = '%s/%s alias vhid %s';
    } elseif (is_ipaddrv6($vip['subnet'])) {
        $ifcfrmt[] = 'inet6 %s prefixlen %s alias vhid %s';
    } else {
        return; /* invalid */
    }

    $ifcargs[] = $vip['subnet'];
    $ifcargs[] = $vip['subnet_bits'];
    $ifcargs[] = $vip['vhid'];

    mwexecf($ifcfrmt, $ifcargs);

    /**
     *  XXX this is pretty flaky.
     *      If we configure peer[6] during setup, values won't stick, they appear to be flushed when
     *      the initial address is set.
     */
    $ifcfrmt = ['/sbin/ifconfig %s vhid %s'];
    $ifcargs = [$device, $vip['vhid']];

    if (empty($vip['peer']) || $vip['peer'] == '224.0.0.18') {
        $ifcfrmt[] = 'mcast';
    } else {
        $ifcargs[] = $vip['peer'];
        $ifcfrmt[] = 'peer %s';
    }

    if (empty($vip['peer6']) || $vip['peer6'] == 'ff02::12') {
        $ifcfrmt[] = 'mcast6';
    } else {
        $ifcargs[] = $vip['peer6'];
        $ifcfrmt[] = 'peer6 %s';
    }

    mwexecf($ifcfrmt, $ifcargs);
}

function _interfaces_wlan_clone($device, $wlcfg)
{
    /*
     * Check to see if interface has been cloned as of yet.
     * If it has not been cloned then go ahead and clone it.
     */
    $needs_clone = false;

    /* XXX historic fallback if we do not use the model */
    $wlcfg_mode = $wlcfg['mode'] ?? 'bss';

    if (does_interface_exist($device)) {
        $ifconfig_str = shell_safe('/sbin/ifconfig %s', $device);
        if (($wlcfg_mode == 'hostap') && !preg_match('/hostap/si', $ifconfig_str)) {
            log_msg("Interface {$device} changed to hostap mode");
            $needs_clone = true;
        }
        if (($wlcfg_mode == 'adhoc') && !preg_match('/adhoc/si', $ifconfig_str)) {
            log_msg("Interface {$device} changed to adhoc mode");
            $needs_clone = true;
        }
        if (($wlcfg_mode == 'bss') && preg_match('/hostap|adhoc/si', $ifconfig_str)) {
            log_msg("Interface {$device} changed to infrastructure mode");
            $needs_clone = true;
        }
    } else {
        $needs_clone = true;
    }

    if ($needs_clone) {
        $baseif = interfaces_wlan_base($wlcfg['if']);

        legacy_interface_destroy($device);

        $wlan_frmt = ['/sbin/ifconfig wlan create wlandev %s'];
        $wlan_args = [$baseif];

        if (in_array($wlcfg_mode, ['adhoc', 'hostap'])) {
            $wlan_frmt[] = 'wlanmode %s';
            $wlan_args[] = $wlcfg_mode;
        }

        $wlan_frmt[] = 'bssid name %s';
        $wlan_args[] = $device;

        if (mwexecf($wlan_frmt, $wlan_args)) {
            log_msg("Failed to clone interface {$baseif} to {$device}", LOG_ERR);
            return null;
        }

        file_put_contents("/tmp/{$device}_oldmac", get_interface_mac($device));
    }

    return $device;
}

function interfaces_wlan_configure($device, $linkup = false)
{
    /* Historically, $linkup early return is needed in order to
     * fix causing link flaps when in rc.linkup, but that is only
     * because this function tries to bring down all siblings
     * and then puts them back up which would cause a cascasde of
     * rc.linkup calls that never stop.
     *
     * A better appraoch would be to stop doing that or make a
     * $batch variable so that we don't taint other interfaces
     * when we don't need to.
     */
    if (strpos($device, '_wlan') === false || $linkup) {
        return;
    }

    $wlmdl = new \OPNsense\Interfaces\Wlan();
    $wlcfg = $wlmdl->getConfig($device);

   /*
    * Open up a shell script that will be used to output the commands.
    * since wireless is changing a lot, these series of commands are fragile
    * and will sometimes need to be verified by a operator by executing the command
    * and returning the output of the command to the developers for inspection.  Please
    * do not change this routine from a shell script to individual exec commands.  -sullrich
    */

    $fd_set = fopen("/tmp/{$device}_setup.sh", "w");
    fwrite($fd_set, "#!/bin/sh\n");
    fwrite($fd_set, "# wireless configuration script.\n\n");

    /* Set all wireless ifconfig variables (split up to get rid of needed checking) */
    $wl_sysctl = [];
    $wlcmd = [];

    /* Make sure it's up */
    $wlcmd[] = "up";

    if (!empty($wlcfg['standard'])) {
        /* Set a/b/g standard */
        $standard = str_replace(" Turbo", "", $wlcfg['standard']);
        $wlcmd[] = "mode " . escapeshellarg($standard);

        /*
         * XXX: Disable ampdu for now on mwl when running in 11n mode
         * to prevent massive packet loss under certain conditions.
         */
        if (preg_match("/^mwl/i", $device) && ($standard == "11ng" || $standard == "11na")) {
            $wlcmd[] = "-ampdu";
        }
    }

    if (!empty($wlcfg['ssid'])) {
        /* Set ssid */
        $wlcmd[] = "ssid " . escapeshellarg($wlcfg['ssid']);
    }

    if (isset($wlcfg['protmode']) && $wlcfg['protmode'] != '') {
        /* Set 802.11g protection mode */
        $wlcmd[] = "protmode " . escapeshellarg($wlcfg['protmode']);
    }

    /* set wireless channel value */
    if (isset($wlcfg['channel']) && $wlcfg['channel'] != '') {
        if ($wlcfg['channel'] == "0") {
            $wlcmd[] = "channel any";
        } else {
            $wlcmd[] = "channel " . escapeshellarg($wlcfg['channel']);
        }
    }

    /* Set antenna diversity value */
    if (isset($wlcfg['diversity']) && $wlcfg['diversity'] != '') {
        $wl_sysctl[] = "diversity=" . escapeshellarg($wlcfg['diversity']);
    }

    /* Set txantenna value */
    if (isset($wlcfg['txantenna']) && $wlcfg['txantenna'] != '') {
        $wl_sysctl[] = "txantenna=" . escapeshellarg($wlcfg['txantenna']);
    }

    /* Set rxantenna value */
    if (isset($wlcfg['rxantenna']) && $wlcfg['rxantenna'] != '') {
        $wl_sysctl[] = "rxantenna=" . escapeshellarg($wlcfg['rxantenna']);
    }

    /* Set wireless hostap mode */
    if ($wlcfg['mode'] == 'hostap') {
        $wlcmd[] = "mediaopt hostap";
    } else {
        $wlcmd[] = "-mediaopt hostap";
    }

    /* Set wireless adhoc mode */
    if ($wlcfg['mode'] == 'adhoc') {
        $wlcmd[] = "mediaopt adhoc";
    } else {
        $wlcmd[] = "-mediaopt adhoc";
    }

    /* Not necessary to set BSS mode as this is default if adhoc and/or hostap is NOT set */

    /* handle hide ssid option */
    if (!empty($wlcfg['hidessid'])) {
        $wlcmd[] = "hidessid";
    } else {
        $wlcmd[] = "-hidessid";
    }

    /* handle pureg (802.11g) only option */
    if (!empty($wlcfg['pureg'])) {
        $wlcmd[] = "mode 11g pureg";
    } else {
        $wlcmd[] = "-pureg";
    }

    /* handle puren (802.11n) only option */
    if (!empty($wlcfg['puren'])) {
        $wlcmd[] = "puren";
    } else {
        $wlcmd[] = "-puren";
    }

    /* enable apbridge option */
    if (!empty($wlcfg['apbridge'])) {
        $wlcmd[] = "apbridge";
    } else {
        $wlcmd[] = "-apbridge";
    }

    /* handle turbo option */
    if (!empty($wlcfg['turbo'])) {
        $wlcmd[] = "mediaopt turbo";
    } else {
        $wlcmd[] = "-mediaopt turbo";
    }

    /* handle wme option */
    if (!empty($wlcfg['wme'])) {
        $wlcmd[] = "wme";
    } else {
        $wlcmd[] = "-wme";
    }

    /* set up wep if enabled */
    if (!empty($wlcfg['wep']['enable']) && !empty($wlcfg['wep']['keys'])) {
        $wepset = '';
        switch ($wlcfg['wpa']['auth_algs']) {
            case "1":
                $wepset .= "authmode open wepmode on ";
                break;
            case "2":
                $wepset .= "authmode shared wepmode on ";
                break;
            case "3":
                $wepset .= "authmode mixed wepmode on ";
        }
        $i = 1;
        foreach (explode("\n", $wlcfg['wep']['keys']) as $wepkey) {
            $wepset .= "wepkey " . escapeshellarg("{$i}:{$wepkey}") . " ";
            $i++;
        }
        $wlcmd[] = "weptxkey 1 ";
        $wlcmd[] = $wepset;
    } else {
        $wlcmd[] = 'authmode open wepmode off';
    }

    interfaces_wlan_reset($device);

    /* generate wpa_supplicant/hostap config if wpa is enabled */
    switch ($wlcfg['mode']) {
        case 'bss':
            $authentication = [];
            if (!empty($wlcfg['wpa']['enable'])) {
                if ($wlcfg['wpa']['wpa_key_mgmt'] == 'WPA-EAP' && !empty($wlcfg['wpa']['wpa_eap_method'])) {
                    switch ($wlcfg['wpa']['wpa_eap_method']) {
                        case 'PEAP':
                        case 'TTLS':
                            $authentication[] = "password=\"{$wlcfg['wpa']['passphrase']}\"";
                            switch ($wlcfg['wpa']['wpa_eap_p2_auth']) {
                                case 'MD5':
                                    $authentication[] = "phase2=\"auth=MD5\"";
                                    break;
                                case 'MSCHAPv2':
                                    $authentication[] = "phase1=\"peaplabel=0\"";
                                    $authentication[] = "phase2=\"auth=MSCHAPV2\"";
                                    break;
                            }
                            /* fallthrough */
                        case 'TLS':
                            $authentication[] = "identity=\"{$wlcfg['wpa']['identity']}\"";
                            $authentication[] = "eap={$wlcfg['wpa']['wpa_eap_method']}";

                            $all_certs = [];
                            // Generate CA cert and client cert to file
                            foreach (config_read_array('ca', false) as $ca) {
                                if ($wlcfg['wpa']['wpa_eap_cacertref'] == $ca['refid']) {
                                    $all_certs["/var/etc/wpa_supplicant_{$device}_ca.crt"] =
                                        base64_decode($ca['crt']);
                                    $authentication[] = "ca_cert=\"/var/etc/wpa_supplicant_{$device}_ca.crt\"";
                                }
                            }
                            foreach (config_read_array('cert', false) as $cert) {
                                if ($wlcfg['wpa']['wpa_eap_cltcertref'] == $cert['refid']) {
                                    $all_certs["/var/etc/wpa_supplicant_{$device}_clt.crt"] =
                                        base64_decode($cert['crt']);
                                    $all_certs["/var/etc/wpa_supplicant_{$device}_clt.key"] =
                                        base64_decode($cert['prv']);
                                    $authentication[] = "client_cert=\"/var/etc/wpa_supplicant_{$device}_clt.crt\"";
                                    $authentication[] = "private_key=\"/var/etc/wpa_supplicant_{$device}_clt.key\"";
                                }
                            }
                            foreach ($all_certs as $filename => $content) {
                                @touch($filename);
                                @chmod($filename, 0600);
                                @file_put_contents($filename, $content);
                            }
                            break;
                    }
                } else {
                    $authentication[] = "psk=\"{$wlcfg['wpa']['passphrase']}\"";
                }
                $authentication = implode("\n", $authentication);
                $wpa = <<<EOD
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1
#fast_reauth=1
network={
ssid="{$wlcfg['ssid']}"
scan_ssid=1
priority=5
key_mgmt={$wlcfg['wpa']['wpa_key_mgmt']}
$authentication
pairwise={$wlcfg['wpa']['wpa_pairwise']}
group={$wlcfg['wpa']['wpa_pairwise']}
}

EOD;

                @file_put_contents("/var/etc/wpa_supplicant_{$device}.conf", $wpa);
                unset($wpa);
            }
            break;
        case 'hostap':
            if (!empty($wlcfg['wpa']['passphrase'])) {
                $wpa_passphrase = "wpa_passphrase={$wlcfg['wpa']['passphrase']}\n";
            } else {
                $wpa_passphrase = "";
            }
            if (!empty($wlcfg['wpa']['enable'])) {
                $wpa = <<<EOD
interface={$device}
driver=bsd
logger_syslog=-1
logger_syslog_level=0
logger_stdout=-1
logger_stdout_level=0
dump_file=/tmp/hostapd_{$device}.dump
ctrl_interface=/var/run/hostapd
ctrl_interface_group=wheel
#accept_mac_file=/tmp/hostapd_{$device}.accept
#deny_mac_file=/tmp/hostapd_{$device}.deny
#macaddr_acl={$wlcfg['wpa']['macaddr_acl']}
ssid={$wlcfg['ssid']}
debug={$wlcfg['wpa']['debug_mode']}
auth_algs={$wlcfg['wpa']['auth_algs']}
wpa={$wlcfg['wpa']['wpa_mode']}
wpa_key_mgmt={$wlcfg['wpa']['wpa_key_mgmt']}
wpa_pairwise={$wlcfg['wpa']['wpa_pairwise']}
wpa_group_rekey={$wlcfg['wpa']['wpa_group_rekey']}
wpa_gmk_rekey={$wlcfg['wpa']['wpa_gmk_rekey']}
wpa_strict_rekey={$wlcfg['wpa']['wpa_strict_rekey']}
{$wpa_passphrase}

EOD;

                if (!empty($wlcfg['wpa']['rsn_preauth'])) {
                    $wpa .= <<<EOD
# Enable the next lines for preauth when roaming. Interface = wired or wireless interface talking to the AP you want to roam from/to
rsn_preauth=1
rsn_preauth_interfaces={$device}

EOD;
                }
                if (!empty($wlcfg['wpa']['ieee8021x'])) {
                    $wpa .= "ieee8021x=1\n";

                    if (!empty($wlcfg['auth_server_addr']) && !empty($wlcfg['auth_server_shared_secret'])) {
                        $auth_server_port = "1812";
                        if (!empty($wlcfg['auth_server_port']) && is_numeric($wlcfg['auth_server_port'])) {
                            $auth_server_port = intval($wlcfg['auth_server_port']);
                        }
                        $wpa .= <<<EOD

auth_server_addr={$wlcfg['auth_server_addr']}
auth_server_port={$auth_server_port}
auth_server_shared_secret={$wlcfg['auth_server_shared_secret']}

EOD;
                        if (!empty($wlcfg['auth_server_addr2']) && !empty($wlcfg['auth_server_shared_secret2'])) {
                            $auth_server_port2 = "1812";
                            if (!empty($wlcfg['auth_server_port2']) && is_numeric($wlcfg['auth_server_port2'])) {
                                $auth_server_port2 = intval($wlcfg['auth_server_port2']);
                            }

                            $wpa .= <<<EOD
auth_server_addr={$wlcfg['auth_server_addr2']}
auth_server_port={$auth_server_port2}
auth_server_shared_secret={$wlcfg['auth_server_shared_secret2']}

EOD;
                        }
                    }
                }

                @file_put_contents("/var/etc/hostapd_{$device}.conf", $wpa);
                unset($wpa);
            }
            break;
    }

    /*
     *    all variables are set, lets start up everything
     */

    $baseif = interfaces_wlan_base($device);
    preg_match("/^(.*?)([0-9]*)$/", $baseif, $baseif_split);
    $wl_sysctl_prefix = 'dev.' . $baseif_split[1] . '.' . $baseif_split[2];

    /* set sysctls for the wireless interface */
    if (!empty($wl_sysctl)) {
        fwrite($fd_set, "# sysctls for {$baseif}\n");
        foreach ($wl_sysctl as $wl_sysctl_line) {
            fwrite($fd_set, exec_safe('/sbin/sysctl %s.%s', [$wl_sysctl_prefix, $wl_sysctl_line]) . PHP_EOL);
        }
    }

    if (!empty($wlcfg['wpa']['enable'])) {
        switch ($wlcfg['mode']) {
            case 'bss':
                fwrite($fd_set, exec_safe('/usr/local/sbin/wpa_supplicant -B -i %s -c %s', [$device, "/var/etc/wpa_supplicant_{$device}.conf"]) . PHP_EOL);
                break;
            case 'hostap':
                fwrite($fd_set, exec_safe('/usr/local/sbin/hostapd -B -P %s %s', ["/var/run/hostapd_{$device}.pid", "/var/etc/hostapd_{$device}.conf"]) . PHP_EOL);
                break;
            default:
                break;
        }
    }

    fclose($fd_set);

    /*
     * Making sure regulatory settings have actually changed
     * before applying, because changing them requires bringing
     * down all wireless networks on the interface.
     */
    $ifconfig_str = shell_safe('/sbin/ifconfig %s', $device);
    $reg_changing = false;

    /* special case for the debug country code */
    if ($wlcfg['regcountry'] == 'DEBUG' && !preg_match("/\sregdomain\s+DEBUG\s/si", $ifconfig_str)) {
        $reg_changing = true;
    } elseif ($wlcfg['regdomain'] && !preg_match("/\sregdomain\s+{$wlcfg['regdomain']}\s/si", $ifconfig_str)) {
        $reg_changing = true;
    } elseif ($wlcfg['regcountry'] && !preg_match("/\scountry\s+{$wlcfg['regcountry']}\s/si", $ifconfig_str)) {
        $reg_changing = true;
    } elseif ($wlcfg['reglocation'] == 'anywhere' && preg_match("/\s(indoor|outdoor)\s/si", $ifconfig_str)) {
        $reg_changing = true;
    } elseif ($wlcfg['reglocation'] && $wlcfg['reglocation'] != 'anywhere' && !preg_match("/\s{$wlcfg['reglocation']}\s/si", $ifconfig_str)) {
        $reg_changing = true;
    }

    if ($reg_changing) {
        /* build a complete list of the wireless clones for this interface */
        $clone_list = [];
        if (does_interface_exist("{$baseif}_wlan0")) {
            $clone_list[] = "{$baseif}_wlan0";
        }
        foreach (config_read_array('wireless', 'clone', false) as $clone) {
            if ($clone['if'] == $baseif) {
                $clone_list[] = $clone['cloneif'];
            }
        }

        /* find which clones are up and bring them down */
        $devices_up = legacy_interface_listget('up');
        $clones_up = [];
        foreach ($clone_list as $clone_if) {
            if (in_array($clone_if, $devices_up)) {
                $clones_up[] = $clone_if;
                mwexecf('/sbin/ifconfig %s down', $clone_if);
            }
        }

        $wlregfrmt = ['/sbin/ifconfig %s'];
        $wlregargs = [$device];

        /* set regulatory domain */
        if ($wlcfg['regdomain']) {
            $wlregfrmt[] = 'regdomain %s';
            $wlregargs[] = $wlcfg['regdomain'];
        }

        /* set country */
        if ($wlcfg['regcountry']) {
            $wlregfrmt[] = 'country %s';
            $wlregargs[] = $wlcfg['regcountry'];
        }

        /* set location */
        if ($wlcfg['reglocation']) {
            $wlregfrmt[] = '%s';
            $wlregargs[] = $wlcfg['reglocation'];
        }

        /* apply the regulatory settings */
        mwexecf($wlregfrmt, $wlregargs);

        /* bring the clones back up that were previously up */
        foreach ($clones_up as $clone_if) {
            mwexecf('/sbin/ifconfig %s up', $clone_if);

            /*
             * Rerun the setup script for the interface if it isn't this interface, the interface
             * is in infrastructure mode, and WPA is enabled.
             * This can be removed if wpa_supplicant stops dying when you bring the interface down.
             */
            if ($clone_if != $device) {
                $_wlcfg = $wlmdl->getConfig($device);
                if (!empty($_wlcfg['wpa']['enable']) && $_wlcfg['mode'] == 'bss') {
                    mwexecf('/bin/sh %s', "/tmp/{$clone_if}_setup.sh");
                }
            }
        }
    }

    if (!empty($standard)) {
        /*
         * The mode must be specified in a separate command before ifconfig
         * will allow the mode and channel at the same time in the next.
         *
         * XXX but we do not have the standard when wireless was not configured...
         */
        mwexecf('/sbin/ifconfig %s mode %s', [$device, $standard]);
    }

    /* configure wireless */
    mwexecf('/sbin/ifconfig %s ' . implode(' ', $wlcmd), $device);

    /* configure txpower setting (it has been known to fail so run it separately) */
    if (!empty($wlcfg['txpower'])) {
        mwexecf('/sbin/ifconfig %s txpower %s', [$device, $wlcfg['txpower']]);
    }

    sleep(1); /* XXX historic sleep */

    /* execute hostapd and wpa_supplicant if required in shell */
    mwexecf('/bin/sh %s', "/tmp/{$device}_setup.sh");
}

function interfaces_wlan_reset($device)
{
    /*
     * hostapd and wpa_supplicant do not need to be running when the
     * interface is down.  They will also use 100% CPU if running after
     * the wireless clone gets deleted.
     */
    if (strpos($device, '_wlan') !== false) {
        mwexecf("/bin/pkill -f \"wpa_supplicant .*\"%s\"\\.conf\"\n", $device);
        killbypid("/var/run/hostapd_{$device}.pid");
    }
}

function interface_static_configure($interface, $wancfg)
{
    if (empty($wancfg['ipaddr']) || !is_ipaddrv4($wancfg['ipaddr']) || $wancfg['subnet'] == '') {
        return;
    }

    mwexecf('/sbin/ifconfig %s inet %s/%s', [$wancfg['if'], $wancfg['ipaddr'], $wancfg['subnet']]);
}

function interface_static6_configure($interface, $wancfg)
{
    if (empty($wancfg['ipaddrv6']) || !is_ipaddrv6($wancfg['ipaddrv6']) || $wancfg['subnetv6'] == '') {
        return;
    }

    mwexecf('/sbin/ifconfig %s inet6 %s prefixlen %s no_dad up', [$wancfg['if'], $wancfg['ipaddrv6'], $wancfg['subnetv6']]);
}

function interfaces_addresses_flush($device, $family = 4, $ifconfig_details = null)
{
    $family = $family === 6 ? 6 : 4;

    foreach (array_keys(interfaces_addresses($device, true, $ifconfig_details)) as $tmpiface) {
        $tmpip = $tmpiface;

        if (is_linklocal($tmpip)) {
            /* never delete link-local */
            continue;
        } elseif (is_ipaddrv6($tmpip) || is_subnetv6($tmpip)) {
            if ($family != 6) {
                continue;
            }
        } elseif (is_subnetv4($tmpiface)) {
            if ($family != 4) {
                continue;
            }
            $tmpip = explode('/', $tmpiface)[0];
        }

        legacy_interface_deladdress($device, $tmpip, $family);
    }
}

function interface_configure_mtu($device, $mtu, $ifconfig_details)
{
    if (interfaces_vlan_match($device)) {
        $parent_device = interface_parent_devices($device)[0];
        $parent_mtu = $mtu + 4;
        $force = false;

        $ifname = convert_real_interface_to_friendly_interface_name($parent_device);
        $parent_cfg = config_read_array('interfaces', $ifname, false);
        if (isset($parent_cfg['enable']) && !empty($parent_cfg['mtu'])) {
            $parent_mtu = $parent_cfg['mtu'];
            $force = true;
        }

        if ($force || $mtu > $ifconfig_details[$parent_device]['mtu']) {
            /* configure parent MTU recursively to avoid a fail for current device MTU requirement */
            interface_configure_mtu($parent_device, $parent_mtu, $ifconfig_details);
        }
    }

    if ($mtu != $ifconfig_details[$device]['mtu']) {
        legacy_interface_mtu($device, $mtu);
    }
}

function interface_configure($verbose = false, $interface = 'wan', $reload = false, $linkup = false, $batch = false, $all_devices = null)
{
    $wancfg = config_read_array('interfaces', $interface, false);
    $loaded = [];

    if (!isset($wancfg['enable'])) {
        return $loaded;
    }

    $wandescr = !empty($wancfg['descr']) ? $wancfg['descr'] : strtoupper($interface);
    $ifdescr = sprintf('%s (%s)', $wandescr, $interface);

    $device = $realhwif = $wancfg['if'];
    $realifv6 = get_real_interface($interface, 'inet6');

    $all_devices ??= plugins_devices();

    $ppps_hardware = interface_ppps_hardware($device);
    if (count($ppps_hardware)) {
        $realhwif = $ppps_hardware[0]; /* XXX support all MLPPP devices */
    }

    if ($reload) {
        foreach ($all_devices as $one_device) {
            if (empty($one_device['function']) || empty($one_device['names']) || !$one_device['reload']) {
                continue;
            }

            if (in_array($realhwif, array_keys($one_device['names']))) {
                log_msg("Device $realhwif requires reload for $interface, configuring now");
                call_user_func_array($one_device['function'], [$realhwif]);
            }
        }
    }

    $ifconfig_details = legacy_interfaces_details();
    if ($device != $realhwif && empty($ifconfig_details[$realhwif])) {
        log_msg(sprintf('Unable to configure nonexistent interface %s (%s)', $interface, $realhwif), LOG_ERR);
        return $loaded;
    }

    service_log(sprintf('Configuring %s interface...', $wandescr), $verbose);

    if (!empty($wancfg['ipaddr'])) {
        interfaces_addresses_flush($device, 4, $ifconfig_details);
    }

    if (!empty($wancfg['ipaddrv6']) && (!$linkup || empty($wancfg['track6-interface']))) {
        interfaces_addresses_flush($realifv6, 6, $ifconfig_details);
    }

    /* get expected and current MAC address from the configuration and system */
    $mac_prev = $ifconfig_details[$realhwif]['macaddr'] ?? '';
    $mac_next = !empty($wancfg['spoofmac']) ? $wancfg['spoofmac'] : ($ifconfig_details[$realhwif]['macaddr_hw'] ?? '');

    /*
     * Disable MAC spoofing if the device type does not support it,
     * its use is prohibited or when it is otherwise reserved.
     */
    foreach ($all_devices as $one_device) {
        if (preg_match('/' . $one_device['pattern'] . '/', $realhwif)) {
            if ($one_device['spoofmac'] == false) {
                $mac_next = '';
            }
            break;
        }
    }

    /* in case of LAGG the empty MAC may be used which we need to ignore */
    if ($mac_next == '00:00:00:00:00:00') {
        $mac_next = '';
    }

    /*
     * Do not try to reapply the spoofed MAC if it's already applied.
     * When ifconfig link is used, it cycles the interface down/up,
     * which triggers the interface config again, which attempts to
     * spoof the MAC again which cycles the link again.
     */
    if (!empty($mac_prev) && !empty($mac_next) && strcasecmp($mac_prev, $mac_next)) {
        /*
         * When the hardware interface matches the IPv6 interface where we set
         * the MAC address we can assist in providing the accompanying link-local
         * address (EUI-64 embedded MAC address) by nudging the kernel to reapply
         * this address due to the auto_linklocal field which we do not operate
         * unless for bridges, but that one is a reversed use case.
         *
         * Delete all link-local addresses and send the "down" event to bring
         * the kernel into the transition where it will auto-add the right
         * address on the following "up" event.
         */
        $mac_frmt = ['/sbin/ifconfig %s link %s'];
        $mac_args = [$realhwif, $mac_next];

        if ($realhwif == $realifv6) {
            $ll_found = false;

            foreach (array_keys(interfaces_addresses($realifv6, true, $ifconfig_details)) as $tmpiface) {
                if (is_linklocal($tmpiface)) {
                    $tmpip = explode('%', $tmpiface)[0];
                    legacy_interface_deladdress($realifv6, $tmpip, 6);
                    $ll_found = true;
                }
            }

            if ($ll_found) {
                $mac_frmt[] = 'down';
            }
        }

        mwexecf($mac_frmt, $mac_args);
    }

    if (!empty($wancfg['media'])) {
        $intf_details = $ifconfig_details[$realhwif];
        /* sanitizing current media to avoid mismatching on change detection */
        $media_changed = stripos(explode('(', $intf_details['media_raw'])[0], $wancfg['media']) == false;
        if (!empty($wancfg['mediaopt'])) {
            /*
             * XXX Not sanitizing current media here, because in
             * testing 'mediaopt' was not working consistently and
             * may even differ per driver.  If someone set 'media'
             * it will very likely be set once with the right
             * 'mediaopt' so the behaviour should be consistent.
             */
            $media_changed |= stripos($intf_details['media_raw'], $wancfg['mediaopt']) == false;
        }
        if ($media_changed) {
            $cmd_frmt = ['/sbin/ifconfig %s'];
            $cmd_args = [$realhwif];

            if (!empty($wancfg['media'])) {
                $cmd_frmt[] = 'media %s';
                $cmd_args[] = $wancfg['media'];
            }

            if (!empty($wancfg['mediaopt'])) {
                $cmd_frmt[] = 'mediaopt %s';
                $cmd_args[] = $wancfg['mediaopt'];
            }

            mwexecf($cmd_frmt, $cmd_args);
        }
    }

    /* set p(ermanent)-promiscuous mode required for e.g. VLAN MAC spoofing */
    if (in_array('ppromisc', $ifconfig_details[$realhwif]['flags'] ?? []) !== !empty($wancfg['promisc'])) {
        mwexecf('/sbin/ifconfig %s %spromisc', [$realhwif, empty($wancfg['promisc']) ? '-' : '']);
    }

    /* apply interface hardware settings (TSO, LRO, ..) */
    _interfaces_hardware($realhwif, $ifconfig_details);

    if (!empty($wancfg['mtu'])) {
        interface_configure_mtu($realhwif, $wancfg['mtu'], $ifconfig_details);
    }

    /* XXX start additional daemons on this interface now: needs a plugin facility */
    if (!interface_ppps_carp_configure($interface)) {
        /* return early since PPP is not going to come up either way */
        return $loaded;
    }
    interfaces_wlan_configure($device, $linkup);

    switch ($wancfg['ipaddr'] ?? 'none') {
        case 'dhcp':
            interface_dhcp_configure($interface);
            break;
        default:
            interface_static_configure($interface, $wancfg);
            break;
    }

    mwexecf('/sbin/ifconfig %s inet6 -accept_rtadv description %s', [$device, $ifdescr]);

    switch (is_ipv6_allowed() ? ($wancfg['ipaddrv6'] ?? 'none') : 'none') {
        case 'slaac':
        case 'dhcp6':
            /* setting this here is mandatory in conjunction with ppp-ipv6.php, see #10828 */
            mwexecf('/sbin/ifconfig %s inet6 accept_rtadv -no_dad -ifdisabled up', $device);

            if (!interface_ppps_bound($interface)) {
                interface_dhcpv6_prepare($interface, $wancfg);
                interface_dhcpv6_configure($interface, $wancfg);
            }
            break;
        case 'linklocal':
            mwexecf('/sbin/ifconfig %s inet6 -accept_rtadv -no_dad -ifdisabled up', $device);
            break;
        case '6rd':
            mwexecf('/sbin/ifconfig %s inet6 -no_dad description %s up', [$realifv6, $ifdescr]);
            interface_6rd_configure($interface, $wancfg, $reload || $linkup);
            break;
        case '6to4':
            mwexecf('/sbin/ifconfig %s inet6 -no_dad description %s up', [$realifv6, $ifdescr]);
            interface_6to4_configure($interface, $wancfg, $reload || $linkup);
            break;
        case 'idassoc6':
        case 'track6':
            interface_track6_configure($interface, $wancfg, $reload, $linkup);
            break;
        case 'none':
            /* no extra changes: "no_dad" and "ifdisabled" are not touched esp. relevant for tunnels */
            break;
        default:
            if (!interface_ppps_bound($interface)) {
                interface_static6_configure($interface, $wancfg);
            }
            break;
    }

    interfaces_vips_configure($interface, null, !$batch);
    interfaces_neighbors_configure($interface, $ifconfig_details);

    /* XXX device member plugin hook */
    link_interface_to_bridge($interface, $device, $ifconfig_details);

    service_log("done.\n", $verbose);

    if ($reload && !$batch) {
        system_routing_configure($verbose, $interface);
        plugins_configure('ipsec', $verbose, [$interface]);
        plugins_configure('dhcp', $verbose);
        plugins_configure('dns', $verbose, [$interface]);
        plugins_configure('updateip', $verbose, [$interface]);
    }

    /* XXX device dependency plugin hook */
    $loaded = array_merge($loaded, link_interface_to_gre($interface, true));
    $loaded = array_merge($loaded, link_interface_to_gif($interface, true));

    /* XXX reload routes for linked devices -- not great but also not avoidable at the moment */
    interfaces_restart_by_device($verbose, $loaded, false);

    return $loaded;
}

function interface_track6_configure($interface, $lancfg, $reload = false, $linkup = false)
{
    if (!is_array($lancfg) || empty($lancfg['track6-interface'])) {
        return;
    }

    $wancfg = config_read_array('interfaces', $lancfg['track6-interface'], false);

    if (!isset($wancfg['enable'])) {
        log_msg("Interface {$interface} tracking nonexistent interface {$lancfg['track6-interface']}", LOG_ERR);
        return;
    }

    $cmd_frmt = ['/sbin/ifconfig %s inet6 %sifdisabled -no_dad'];
    $cmd_args = [$lancfg['if']];
    if (isset($lancfg['enable'])) {
        $cmd_frmt[] = 'up';
        $cmd_args[] = '-';
    } else {
        $cmd_args[] = '';
    }

    mwexecf($cmd_frmt, $cmd_args);

    if ($linkup) {
        return;
    }

    switch ($wancfg['ipaddrv6']) {
        case '6to4':
            interface_track6_6to4_configure($interface, $lancfg);
            waitfordad();
            break;
        case '6rd':
            interface_track6_6rd_configure($interface, $lancfg);
            waitfordad();
            break;
        case 'dhcp6':
            if ($reload || !isset($lancfg['enable'])) {
                interface_dhcpv6_prepare($lancfg['track6-interface'], $wancfg);
                killbypid('/var/run/dhcp6c.pid', 'HUP');
            }
            break;
    }
}

function interface_track6_6rd_configure($interface, $lancfg)
{
    if (!isset($lancfg['enable'])) {
        /* deconfiguring is done elsewhere as it simply removes addresses */
        return;
    }

    $wancfg = config_read_array('interfaces', $lancfg['track6-interface'], false);

    if (empty($wancfg)) {
        log_msg("Interface {$interface} tracking nonexistent interface {$lancfg['track6-interface']}", LOG_ERR);
        return;
    }

    $ip4address = get_interface_ip($lancfg['track6-interface']);

    if (!is_ipaddrv4($ip4address)) {
        log_msg("The interface IPv4 address '{$ip4address}' on interface '{$lancfg['track6-interface']}' is invalid, not configuring 6RD tracking", LOG_ERR);
        return;
    }

    $hexwanv4 = return_hex_ipv4($ip4address);

    /* create the long prefix notation for math, save the prefix length */
    $rd6prefix = explode('/', $wancfg['prefix-6rd']);
    $rd6prefixlen = $rd6prefix[1];
    $rd6prefix = Net_IPv6::uncompress($rd6prefix[0]);

    /* binary presentation of the prefix for all 128 bits. */
    $rd6lanbin = convert_ipv6_to_128bit($rd6prefix);

    /* just save the left prefix length bits */
    $rd6lanbin = substr($rd6lanbin, 0, $rd6prefixlen);
    /* add the v4 address, offset n bits from the left */
    $rd6lanbin .= substr(sprintf("%032b", hexdec($hexwanv4)), (0 + $wancfg['prefix-6rd-v4plen']), 32);

    /* add the custom prefix id, max 32bits long? (64 bits - (prefixlen + (32 - v4plen)) */
    /* 64 - (37 + (32 - 17)) = 8 == /52 */
    $restbits = 64 - ($rd6prefixlen + (32 - $wancfg['prefix-6rd-v4plen']));
    // echo "64 - (prefixlen {$rd6prefixlen} + v4len (32 - {$wancfg['prefix-6rd-v4plen']})) = {$restbits} \n";
    $rd6lanbin .= substr(sprintf("%032b", str_pad($lancfg['track6-prefix-id'], 32, "0", STR_PAD_LEFT)), (32 - $restbits), 32);
    /* fill the rest out with zeros */
    $rd6lanbin = str_pad($rd6lanbin, 128, "0", STR_PAD_RIGHT);

    /* convert the 128 bits for the lan address back into a valid IPv6 address */
    $rd6lan = convert_128bit_to_ipv6($rd6lanbin) . (1 + get_interface_number_track6($lancfg['track6-interface'], $interface));

    list ($oip) = interfaces_primary_address6($interface);
    if (!empty($oip)) {
        mwexecf('/sbin/ifconfig %s inet6 %s delete', [$lancfg['if'], $oip]);
    }

    log_msg("rd6 {$interface} with ipv6 address {$rd6lan} based on {$lancfg['track6-interface']} ipv4 {$ip4address}");
    mwexecf('/sbin/ifconfig %s inet6 %s prefixlen 64', [$lancfg['if'], $rd6lan]);
}

function interface_track6_6to4_configure($interface, $lancfg)
{
    if (!isset($lancfg['enable'])) {
        /* deconfiguring is done elsewhere as it simply removes addresses */
        return;
    }

    $ip4address = get_interface_ip($lancfg['track6-interface']);

    if (!is_ipaddrv4($ip4address) || is_private_ipv4($ip4address)) {
        log_msg("The interface IPv4 address '{$ip4address}' on interface '{$lancfg['track6-interface']}' is not public, not configuring 6to4 tracking", LOG_ERR);
        return;
    }

    $hexwanv4 = return_hex_ipv4($ip4address);

    /* create the long prefix notation for math, save the prefix length */
    $sixto4prefix = "2002::";
    $sixto4prefixlen = 16;
    $sixto4prefix = Net_IPv6::uncompress($sixto4prefix);

    /* binary presentation of the prefix for all 128 bits. */
    $sixto4lanbin = convert_ipv6_to_128bit($sixto4prefix);

    /* just save the left prefix length bits */
    $sixto4lanbin = substr($sixto4lanbin, 0, $sixto4prefixlen);
    /* add the v4 address */
    $sixto4lanbin .= sprintf("%032b", hexdec($hexwanv4));
    /* add the custom prefix id */
    $sixto4lanbin .= sprintf("%016b", $lancfg['track6-prefix-id']);
    /* fill the rest out with zeros */
    $sixto4lanbin = str_pad($sixto4lanbin, 128, "0", STR_PAD_RIGHT);

    /* convert the 128 bits for the lan address back into a valid IPv6 address */
    $sixto4lan = convert_128bit_to_ipv6($sixto4lanbin) . (1 + get_interface_number_track6($lancfg['track6-interface'], $interface));

    list ($oip) = interfaces_primary_address6($interface);
    if (!empty($oip)) {
        mwexecf('/sbin/ifconfig %s inet6 %s delete', [$lancfg['if'], $oip]);
    }

    log_msg("6to4 {$interface} with ipv6 address {$sixto4lan} based on {$lancfg['track6-interface']} ipv4 {$ip4address}");
    mwexecf('/sbin/ifconfig %s inet6 %s prefixlen 64', [$lancfg['if'], $sixto4lan]);
}

function interface_6rd_configure($interface, $wancfg, $update = false)
{
    if (!is_array($wancfg)) {
        return;
    }

    $ip4address = get_interface_ip($interface);

    if (!is_ipaddrv4($ip4address)) {
        log_msg("The interface IPv4 address '{$ip4address}' on interface '{$interface}' is invalid, not configuring 6RD tunnel", LOG_ERR);
        return false;
    }

    $hexwanv4 = return_hex_ipv4(!empty($wancfg['prefix-6rd-v4addr']) ? $wancfg['prefix-6rd-v4addr'] : $ip4address);

    if (!is_numeric($wancfg['prefix-6rd-v4plen']) || $wancfg['prefix-6rd-v4plen'] < 0 || $wancfg['prefix-6rd-v4plen'] > 32) {
        log_msg("The interface IPv4 prefix '{$wancfg['prefix-6rd-v4plen']}' on interface '{$interface}' is invalid, assuming zero", LOG_WARNING);
        $wancfg['prefix-6rd-v4plen'] = 0;
    }

    /* create the long prefix notation for math, save the prefix length */
    $rd6prefix = explode('/', $wancfg['prefix-6rd']);
    $rd6prefix_isp = $rd6prefix[0];
    $rd6prefixlen = $rd6prefix[1];
    $rd6prefix = Net_IPv6::uncompress($rd6prefix[0]);

    /* binary presentation of the prefix for all 128 bits. */
    $rd6prefixbin = convert_ipv6_to_128bit($rd6prefix);

    /* just save the left prefix length bits */
    $rd6prefixbin = substr($rd6prefixbin, 0, $rd6prefixlen);

    /* if the prefix length is not 32 bits we need to shave bits off from the left of the v4 address. */
    $rd6prefixbin .= substr(sprintf("%032b", hexdec($hexwanv4)), $wancfg['prefix-6rd-v4plen'], 32);
    $rd6pdlen = strlen($rd6prefixbin);

    /* fill out the rest with 0's */
    $rd6prefixbin = str_pad($rd6prefixbin, 128, "0", STR_PAD_RIGHT);

    /* convert the 128 bits for the broker address back into a valid IPv6 address */
    $rd6prefix = convert_128bit_to_ipv6($rd6prefixbin);

    /* use gateway inside original prefix to avoid routing issues */
    $rd6brgw = "{$rd6prefix_isp}{$wancfg['gateway-6rd']}";

    $stfiface = "{$interface}_stf";
    legacy_interface_destroy($stfiface);
    legacy_interface_create('stf', $stfiface);
    legacy_interface_flags($stfiface, 'link2');

    $mtu = !empty($wancfg['mtu']) ? $wancfg['mtu'] - 20 : 1280;
    if ($mtu > 1480) {
        $mtu = 1480;
    }
    legacy_interface_mtu($stfiface, $mtu);

    /* use original prefix length for network address to avoid setting the same subnet as on the LAN side (/64 prefix) */
    mwexecf('/sbin/ifconfig %s inet6 %s/%s', [$stfiface, $rd6prefix, $rd6prefixlen]);
    mwexecf('/sbin/ifconfig %s stfv4br %s', [$stfiface, $wancfg['gateway-6rd']]);
    mwexecf('/sbin/ifconfig %s stfv4net %s/%s', [$stfiface, $ip4address, $wancfg['prefix-6rd-v4plen']]);
    mwexecf('/usr/local/sbin/ifctl -i %s -6rd -a %s', [$stfiface, $rd6brgw]);
    mwexecf('/usr/local/sbin/ifctl -i %s -6pd -a %s/%s', [$stfiface, $rd6prefix, $rd6pdlen]);

    $gateways = new \OPNsense\Routing\Gateways();
    $ip4gateway = $gateways->getInterfaceGateway($interface, 'inet');
    system_host_route($wancfg['gateway-6rd'], $ip4gateway);

    link_interface_to_track6($interface, $update);
}

function interface_6to4_configure($interface, $wancfg, $update = false)
{
    if (!is_array($wancfg)) {
        return;
    }

    $ip4address = get_interface_ip($interface);

    if (!is_ipaddrv4($ip4address) || is_private_ipv4($ip4address)) {
        log_msg("The interface IPv4 address '{$ip4address}' on interface '{$interface}' is not public, not configuring 6to4 tunnel", LOG_ERR);
        return;
    }

    /* create the long prefix notation for math, save the prefix length */
    $stfprefixlen = 16;
    $stfprefix = Net_IPv6::uncompress("2002::");
    $stfarr = explode(":", $stfprefix);
    $v4prefixlen = "0";

    /* we need the hex form of the interface IPv4 address */
    $ip4arr = explode(".", $ip4address);
    $hexwanv4 = "";
    foreach ($ip4arr as $octet) {
        $hexwanv4 .= sprintf("%02x", $octet);
    }

    /* we need the hex form of the broker IPv4 address */
    $ip4arr = explode(".", "192.88.99.1");
    $hexbrv4 = "";
    foreach ($ip4arr as $octet) {
        $hexbrv4 .= sprintf("%02x", $octet);
    }

    /* binary presentation of the prefix for all 128 bits. */
    $stfprefixbin = "";
    foreach ($stfarr as $element) {
        $stfprefixbin .= sprintf("%016b", hexdec($element));
    }

    /* just save the left prefix length bits */
    $stfprefixstartbin = substr($stfprefixbin, 0, $stfprefixlen);

    /* if the prefix length is not 32 bits we need to shave bits off from the left of the v4 address. */
    $stfbrokerbin = substr(sprintf("%032b", hexdec($hexbrv4)), $v4prefixlen, 32);
    $stfbrokerbin = str_pad($stfprefixstartbin . $stfbrokerbin, 128, "0", STR_PAD_RIGHT);

    /* for the local subnet too. */
    $stflanbin = substr(sprintf("%032b", hexdec($hexwanv4)), $v4prefixlen, 32);
    $stflanbin = str_pad($stfprefixstartbin . $stflanbin, 128, "0", STR_PAD_RIGHT);

    /* convert the 128 bits for the broker address back into a valid IPv6 address */
    $stfbrarr = [];
    $stfbrbinarr = str_split($stfbrokerbin, 16);
    foreach ($stfbrbinarr as $bin) {
        $stfbrarr[] = dechex(bindec($bin));
    }
    $stfbrgw = Net_IPv6::compress(implode(":", $stfbrarr));

    /* convert the 128 bits for the broker address back into a valid IPv6 address */
    $stflanarr = [];
    $stflanbinarr = str_split($stflanbin, 16);
    foreach ($stflanbinarr as $bin) {
        $stflanarr[] = dechex(bindec($bin));
    }
    $stflan = Net_IPv6::compress(implode(":", $stflanarr));

    $stfiface = "{$interface}_stf";
    legacy_interface_destroy($stfiface);
    legacy_interface_create('stf', $stfiface);
    legacy_interface_flags($stfiface, 'link2');

    $mtu = !empty($wancfg['mtu']) ? $wancfg['mtu'] - 20 : 1280;
    if ($mtu > 1480) {
        $mtu = 1480;
    }
    legacy_interface_mtu($stfiface, $mtu);

    mwexecf('/sbin/ifconfig %s inet6 %s prefixlen 16', [$stfiface, $stflan]);
    mwexecf('/usr/local/sbin/ifctl -i %s -6rd -a %s', [$stfiface, $stfbrgw]);
    mwexecf('/usr/local/sbin/ifctl -i %s -6pd -a %s/48', [$stfiface, $stflan]);

    $gateways = new \OPNsense\Routing\Gateways();
    $ip4gateway = $gateways->getInterfaceGateway($interface, 'inet');
    system_host_route('192.88.99.1', $ip4gateway);

    link_interface_to_track6($interface, $update);
}

function interface_dhcpv6_duid()
{
    /* flush the latest DUID and exit */
    interface_dhcpv6_configure('duidonly', null);
}

function interface_dhcpv6_configure($interface, $wancfg)
{
    $settings = new OPNsense\Interfaces\Settings();

    /* write DUID if override was set */
    if (!$settings->dhcp6_duid->isEmpty()) {
        dhcp6c_duid_write($settings->dhcp6_duid->getValue());
    /* clear DUID if it is faulty */
    } elseif (empty(dhcp6c_duid_read())) {
        dhcp6c_duid_clear();
    }

    if (!is_array($wancfg)) {
        return;
    }

    /* always kill rtsold in case of reconfigure */
    killbypid('/var/run/rtsold.pid');
    @unlink("/tmp/rtsold.{$wancfg['if']}.done");

    $rtsold_frmt = ['/usr/sbin/rtsold -%s -aiu -p %s -A %s -R %s'];
    $rtsold_args = [
        $settings->dhcp6_debug->isEmpty() ? 'd' : 'D',
        '/var/run/rtsold.pid',
        '/usr/local/opnsense/scripts/interfaces/rtsold_script.sh',
        '/usr/local/opnsense/scripts/interfaces/rtsold_resolvconf.sh',
    ];

    /* fire up rtsold for IPv6 RAs first */
    mwexecf($rtsold_frmt, $rtsold_args);

    /*
     * Trigger for hybrid approach to allow reloading without
     * advertisements after timeout which can be necessary.
     * Can be adjusted to fit ISP timing or completely disabled.
     */
    if (!$settings->dhcp6_ratimeout->isEmpty()) {
        mwexecfb('/usr/local/opnsense/scripts/interfaces/rtsold_script.sh %s', [$wancfg['if']]);
    }
}

function interface_dhcpv6_id($interface): string
{
    $ifkeys = array_keys(config_read_array('interfaces', false));
    $id = 0;

    /* XXX detect unique index
     *
     * The index is unique but not stable.  This needs a better
     * approach but there's no alid idea yet beyond "please do
     * not break existing ID scheme".
     * Making it overridable may be a way forward for custom
     * setup and multi-pd use but we will have to see.
     */
    foreach ($ifkeys as $key) {
        if ($key == $interface) {
            return $id;
        }

        $id += 1;
    }

    return '';
}

function interface_dhcpv6_prepare($interface, $wancfg, $cleanup = false)
{
    if (!is_array($wancfg)) {
        return;
    }

    $settings = new OPNsense\Interfaces\Settings();
    $default_id = interface_dhcpv6_id($interface);
    $device = $wancfg['if'];

    $dhcp6cconf = "# generated for {$interface} in {$wancfg['ipaddrv6']} mode\n";

    $cmdargs = [$settings->dhcp6_debug->isEmpty() ? '-d' : '-D'];
    if (!$settings->dhcp6_norelease->isEmpty()) {
        $cmdargs[] = '-n';
    }
    $dhcp6ccommand = join(' ', $cmdargs);

    $dhcp6cconf .= "#EXTRAOPTS={$dhcp6ccommand}\n";
    $dhcp6cconf .= "#RATIMEOUT={$settings->dhcp6_ratimeout->getValue()}\n";

    if (!empty($wancfg['adv_dhcp6_config_file_override'])) {
        $dhcp6cfile = $wancfg['adv_dhcp6_config_file_override_path'];
        if (file_exists($dhcp6cfile)) {
            $dhcp6cconf .= DHCP6_Config_File_Substitutions($wancfg, $device, file_get_contents($dhcp6cfile));
        } else {
            log_msg("DHCP6 config file override does not exist: '{$dhcp6cfile}'", LOG_ERR);
        }
    } elseif (!empty($wancfg['adv_dhcp6_config_advanced'])) {
        $dhcp6cconf .= DHCP6_Config_File_Advanced($interface, $wancfg, $device, $default_id);
    } else {
        $dhcp6cconf .= DHCP6_Config_File_Basic($interface, $wancfg, $device, $default_id);
    }

    if (!$cleanup) {
        @file_put_contents("/var/etc/dhcp6c.{$device}.conf", $dhcp6cconf);
    } else {
        @unlink("/var/etc/dhcp6c.{$device}.conf");
    }

    $dhcp6cconf = '';

    /* merge configs and prepare single instance of dhcp6c for startup */
    foreach (legacy_config_get_interfaces(['enable' => true, 'virtual' => false]) as $_interface => $_wancfg) {
        if (empty($_wancfg['ipaddrv6']) || ($_wancfg['ipaddrv6'] != 'dhcp6' && $_wancfg['ipaddrv6'] != 'slaac')) {
            continue;
        }

        if (file_exists("/var/etc/dhcp6c.{$_wancfg['if']}.conf")) {
            $dhcp6cconf .= file_get_contents("/var/etc/dhcp6c.{$_wancfg['if']}.conf");
        }
    }

    @file_put_contents('/var/etc/dhcp6c.conf', $dhcp6cconf);
}

function DHCP6_Config_File_Basic($interface, $wancfg, $wanif, $default_id)
{
    $dhcp6cconf = '';

    if ($wancfg['ipaddrv6'] == 'slaac') {
        /* for SLAAC interfaces we do fire off a dhcp6 client for just our name servers */
        $dhcp6cconf .= "interface {$wanif} {\n";
        $dhcp6cconf .= "  information-only;\n";
        $dhcp6cconf .= "  request domain-name-servers;\n";
        $dhcp6cconf .= "  request domain-name;\n";
        $dhcp6cconf .= "  script \"/usr/local/opnsense/scripts/interfaces/dhcp6c_script.sh\";\n";
        $dhcp6cconf .= "};\n";
    } elseif ($wancfg['ipaddrv6'] == 'dhcp6') {
        $assoc_pd = [];

        if (is_numeric($wancfg['dhcp6-ia-pd-len'])) {
            if (isset($wancfg['dhcp6-prefix-id']) && is_numeric($wancfg['dhcp6-prefix-id'])) {
                $pd_conf  = "  prefix-interface {$wanif} {\n";
                $pd_conf .= "    sla-id {$wancfg['dhcp6-prefix-id']};\n";
                $pd_conf .= "    sla-len {$wancfg['dhcp6-ia-pd-len']};\n";
                if (isset($wancfg['dhcp6_ifid'])) {
                    $pd_conf .= "    ifid {$wancfg['dhcp6_ifid']};\n";
                }
                $pd_conf .= "  };\n";

                $id = strlen($wancfg['dhcp6_assoc_pd'] ?? '') ? $wancfg['dhcp6_assoc_pd'] : $default_id;
                $assoc_pd[$id] = ($assoc_pd[$id] ?? '') . $pd_conf;
            }

            foreach (link_interface_to_track6($interface) as $friendly => $lancfg) {
                if (is_numeric($lancfg['track6-prefix-id'])) {
                    $trackifv6 = get_real_interface($friendly, 'inet6');
                    $pd_conf  = "  prefix-interface {$trackifv6} {\n";
                    $pd_conf .= "    sla-id {$lancfg['track6-prefix-id']};\n";
                    $pd_conf .= "    sla-len {$wancfg['dhcp6-ia-pd-len']};\n";
                    if (isset($lancfg['track6_ifid'])) {
                        $pd_conf .= "    ifid {$lancfg['track6_ifid']};\n";
                    }
                    $pd_conf .= "  };\n";

                    $id = strlen($lancfg['track6_assoc_pd'] ?? '') ? $lancfg['track6_assoc_pd'] : $default_id;
                    $assoc_pd[$id] = ($assoc_pd[$id] ?? '') . $pd_conf;
                }
            }

            if (!count($assoc_pd)) {
                /* for backwards compatibility always emit a default PD request */
                $assoc_pd[$default_id] = '';
            }

            ksort($assoc_pd, SORT_NUMERIC);
        }

        $dhcp6cconf .= "interface {$wanif} {\n";

        if (!empty($wancfg['dhcp6-information-only'])) {
            $dhcp6cconf .= "  information-only;\n";
        }

        if (!isset($wancfg['dhcp6prefixonly'])) {
            /* request non-temporary address */
            $dhcp6cconf .= "  send ia-na {$default_id};\n";
        }

        if (is_numeric($wancfg['dhcp6-ia-pd-len'])) {
            /* request prefix delegation */
            foreach (array_keys($assoc_pd) as $id) {
                $dhcp6cconf .= "  send ia-pd {$id};\n";
            }
        }

        if (!empty($wancfg['dhcp6_rapid_commit'])) {
            $dhcp6cconf .= "  send rapid-commit;\n";
        }

        if (empty($wancfg['dhcp6_norequest_dns'])) {
            $dhcp6cconf .= "  request domain-name-servers;\n";
            $dhcp6cconf .= "  request domain-name;\n";
        }

        if (!empty($wancfg['dhcp6_send_options'])) {
            foreach (explode("\n", $wancfg['dhcp6_send_options']) as $line) {
                $dhcp6cconf .= sprintf("  send %s;\n", $line);
            }
        }
        if (!empty($wancfg['dhcp6_request_options'])) {
            foreach (explode("\n", $wancfg['dhcp6_request_options']) as $line) {
                $dhcp6cconf .= sprintf("  request %s;\n", $line);
            }
        }

        $dhcp6cconf .= "  script \"/usr/local/opnsense/scripts/interfaces/dhcp6c_script.sh\";\n";
        $dhcp6cconf .= "};\n";

        if (!isset($wancfg['dhcp6prefixonly'])) {
            $dhcp6cconf .= "id-assoc na {$default_id} { };\n";
        }

        foreach ($assoc_pd as $i => $pd_conf) {
            $dhcp6cconf .= "id-assoc pd {$i} {\n";
            if (isset($wancfg['dhcp6-ia-pd-send-hint'])) {
                $preflen = 64 - $wancfg['dhcp6-ia-pd-len'];
                $dhcp6cconf .= "  prefix ::/{$preflen} infinity;\n";
            }
            $dhcp6cconf .= $pd_conf;
            $dhcp6cconf .= "};\n";
        }
    }

    return $dhcp6cconf;
}

function DHCP6_Config_File_Advanced($interface, $wancfg, $wanif, $default_id)
{
    $send_options = "";

    if ($wancfg['adv_dhcp6_interface_statement_send_options'] != '') {
        $options = preg_split('/\s*,\s*(?=(?:[^"]*"[^"]*")*[^"]*$)/', $wancfg['adv_dhcp6_interface_statement_send_options']);
        foreach ($options as $option) {
            $send_options .= "  send {$option};\n";
        }
    }

    $request_options = "";
    if ($wancfg['adv_dhcp6_interface_statement_request_options'] != '') {
        $options = preg_split('/\s*,\s*(?=(?:[^"]*"[^"]*")*[^"]*$)/', $wancfg['adv_dhcp6_interface_statement_request_options']);
        foreach ($options as $option) {
            $request_options .= "  request {$option};\n";
        }
    }

    $information_only = "";
    if (!empty($wancfg['adv_dhcp6_interface_statement_information_only_enable'])) {
        $information_only = "  information-only;\n";
    }

    $script = "  script \"/usr/local/opnsense/scripts/interfaces/dhcp6c_script.sh\";\n";
    if ($wancfg['adv_dhcp6_interface_statement_script'] != '') {
        $script = interfaces_dhcp_safe('  script "%s";', $wancfg['adv_dhcp6_interface_statement_script']);
    }

    $interface_statement  = "interface {$wanif} {\n";
    $interface_statement .= $send_options;
    $interface_statement .= $request_options;
    $interface_statement .= $information_only;
    $interface_statement .= $script;
    $interface_statement .= "};\n";

    $id_assoc_statement_address = "";
    if (!empty($wancfg['adv_dhcp6_id_assoc_statement_address_enable'])) {
        $id_assoc_statement_address .= "id-assoc na ";
        if (is_numeric($wancfg['adv_dhcp6_id_assoc_statement_address_id'])) {
            $id_assoc_statement_address .= "{$wancfg['adv_dhcp6_id_assoc_statement_address_id']}";
        } else {
            $id_assoc_statement_address .= $default_id;
        }
        $id_assoc_statement_address .= " {\n";

        if (
            ($wancfg['adv_dhcp6_id_assoc_statement_address'] != '') &&
            (is_numeric($wancfg['adv_dhcp6_id_assoc_statement_address_pltime']) ||
                $wancfg['adv_dhcp6_id_assoc_statement_address_pltime'] == 'infinity')
        ) {
            $id_assoc_statement_address .= "  address";
            $id_assoc_statement_address .= " {$wancfg['adv_dhcp6_id_assoc_statement_address']}";
            $id_assoc_statement_address .= " {$wancfg['adv_dhcp6_id_assoc_statement_address_pltime']}";
            if (
                is_numeric($wancfg['adv_dhcp6_id_assoc_statement_address_vltime']) ||
                $wancfg['adv_dhcp6_id_assoc_statement_address_vltime'] == 'infinity'
            ) {
                $id_assoc_statement_address .= " {$wancfg['adv_dhcp6_id_assoc_statement_address_vltime']}";
            }
            $id_assoc_statement_address .= ";\n";
        }

        $id_assoc_statement_address  .= "};\n";
    }

    $id_assoc_statement_prefix = "";
    if ($wancfg['adv_dhcp6_id_assoc_statement_prefix_enable'] != '') {
        $id_assoc_statement_prefix .= "id-assoc pd ";
        if (is_numeric($wancfg['adv_dhcp6_id_assoc_statement_prefix_id'])) {
            $id_assoc_statement_prefix .= "{$wancfg['adv_dhcp6_id_assoc_statement_prefix_id']}";
        } else {
            $id_assoc_statement_prefix .= $default_id;
        }
        $id_assoc_statement_prefix .= " {\n";

        if (
            ($wancfg['adv_dhcp6_id_assoc_statement_prefix'] != '') &&
            (is_numeric($wancfg['adv_dhcp6_id_assoc_statement_prefix_pltime']) ||
            $wancfg['adv_dhcp6_id_assoc_statement_prefix_pltime'] == 'infinity')
        ) {
             $id_assoc_statement_prefix .= "  prefix";
             $id_assoc_statement_prefix .= " {$wancfg['adv_dhcp6_id_assoc_statement_prefix']}";
            $id_assoc_statement_prefix .= " {$wancfg['adv_dhcp6_id_assoc_statement_prefix_pltime']}";
            if (
                (is_numeric($wancfg['adv_dhcp6_id_assoc_statement_prefix_vltime'])) ||
                ($wancfg['adv_dhcp6_id_assoc_statement_prefix_vltime'] == 'infinity')
            ) {
                $id_assoc_statement_prefix .= " {$wancfg['adv_dhcp6_id_assoc_statement_prefix_vltime']}";
            }
            $id_assoc_statement_prefix .= ";\n";
        }

        if (isset($wancfg['dhcp6-prefix-id']) && is_numeric($wancfg['dhcp6-prefix-id'])) {
            $id_assoc_statement_prefix .= "  prefix-interface {$wanif} {\n";
            $id_assoc_statement_prefix .= "    sla-id {$wancfg['dhcp6-prefix-id']};\n";
            if (
                ($wancfg['adv_dhcp6_prefix_interface_statement_sla_len'] >= 0) &&
                ($wancfg['adv_dhcp6_prefix_interface_statement_sla_len'] <= 128)
            ) {
                $id_assoc_statement_prefix .= "    sla-len {$wancfg['adv_dhcp6_prefix_interface_statement_sla_len']};\n";
            }
            if (isset($wancfg['dhcp6_ifid'])) {
                $id_assoc_statement_prefix .= "    ifid {$wancfg['dhcp6_ifid']};\n";
            }
            $id_assoc_statement_prefix .= "  };\n";
        }

        foreach (link_interface_to_track6($interface) as $friendly => $lancfg) {
            if (is_numeric($lancfg['track6-prefix-id'])) {
                $trackifv6 = get_real_interface($friendly, 'inet6');
                $id_assoc_statement_prefix .= "  prefix-interface {$trackifv6} {\n";
                $id_assoc_statement_prefix .= "    sla-id {$lancfg['track6-prefix-id']};\n";
                if (
                    ($wancfg['adv_dhcp6_prefix_interface_statement_sla_len'] >= 0) &&
                    ($wancfg['adv_dhcp6_prefix_interface_statement_sla_len'] <= 128)
                ) {
                    $id_assoc_statement_prefix .= "    sla-len {$wancfg['adv_dhcp6_prefix_interface_statement_sla_len']};\n";
                }
                if (isset($lancfg['track6_ifid'])) {
                    $id_assoc_statement_prefix .= "    ifid {$lancfg['track6_ifid']};\n";
                }
                $id_assoc_statement_prefix .= "  };\n";
            }
        }

        $id_assoc_statement_prefix  .= "};\n";
    }

    $authentication_statement = "";
    if (
        ($wancfg['adv_dhcp6_authentication_statement_authname'] != '') &&
        ($wancfg['adv_dhcp6_authentication_statement_protocol'] == 'delayed')
    ) {
        $authentication_statement .= "authentication {$wancfg['adv_dhcp6_authentication_statement_authname']} {\n";
        $authentication_statement .= "  protocol {$wancfg['adv_dhcp6_authentication_statement_protocol']};\n";
        if (preg_match("/(hmac(-)?md5)||(HMAC(-)?MD5)/", $wancfg['adv_dhcp6_authentication_statement_algorithm'])) {
            $authentication_statement .= "  algorithm {$wancfg['adv_dhcp6_authentication_statement_algorithm']};\n";
        }
        if ($wancfg['adv_dhcp6_authentication_statement_rdm'] == 'monocounter') {
            $authentication_statement .= "  rdm {$wancfg['adv_dhcp6_authentication_statement_rdm']};\n";
        }
        $authentication_statement .= "};\n";
    }

    $key_info_statement = "";
    if (
        ($wancfg['adv_dhcp6_key_info_statement_keyname'] != '') &&
        ($wancfg['adv_dhcp6_key_info_statement_realm'] != '') &&
        (is_numeric($wancfg['adv_dhcp6_key_info_statement_keyid'])) &&
        ($wancfg['adv_dhcp6_key_info_statement_secret'] != '')
    ) {
        $key_info_statement .= "keyinfo {$wancfg['adv_dhcp6_key_info_statement_keyname']} {\n";
        $key_info_statement .= "  realm \"{$wancfg['adv_dhcp6_key_info_statement_realm']}\";\n";
        $key_info_statement .= "  keyid {$wancfg['adv_dhcp6_key_info_statement_keyid']};\n";
        $key_info_statement .= "  secret \"{$wancfg['adv_dhcp6_key_info_statement_secret']}\";\n";
        if (preg_match("/((([0-9]{4}-)?[0-9]{2}-[0-9]{2} )?[0-9]{2}:[0-9]{2})|(forever)/", $wancfg['adv_dhcp6_key_info_statement_expire'])) {
            $key_info_statement .= "  expire \"{$wancfg['adv_dhcp6_key_info_statement_expire']}\";\n";
        }
        $key_info_statement .= "};\n";
    }

    $dhcp6cconf  = $interface_statement;
    $dhcp6cconf .= $id_assoc_statement_address;
    $dhcp6cconf .= $id_assoc_statement_prefix;
    $dhcp6cconf .= $authentication_statement;
    $dhcp6cconf .= $key_info_statement;

    $dhcp6cconf = DHCP6_Config_File_Substitutions($wancfg, $wanif, $dhcp6cconf);

    return $dhcp6cconf;
}

function DHCP6_Config_File_Substitutions($wancfg, $wanif, $dhcp6cconf)
{
    return DHCP_Config_File_Substitutions($wancfg, $wanif, $dhcp6cconf);
}

function interfaces_dhcp_safe($format, $args = [], $active = true)
{
    if (!$active) {
        return '';
    }

    if (!is_array($format)) {
        $format = [$format];
    }

    if (!is_array($args)) {
        $args = [$args];
    }

    foreach ($args as $id => $arg) {
        /* do not allow escaping, unqouting or end of statement */
        $args[$id] = str_replace(['\\', '"', ';'], '', $arg);
    }

    return vsprintf(implode(' ', $format), $args) . PHP_EOL;
}

function interfaces_dhcp_split($option)
{
    if (!strlen($option)) {
        return [];
    }

    /* split the option string: some sort of pseudo CSV with inline quoting */
    $args = array_filter(preg_split('/\s*(?<!\\\),\s*(?=(?:[^"]*"[^"]*")*[^"]*$)/', $option));

    foreach ($args as $id => $arg) {
        $ret = ['frmt' => [], 'args' => []];

        /* retransform escaped commas so they can be used verbatim */
        $arg = str_replace('\,', ',', $arg);

        /* make an array of the argument list retaining quotes */
        preg_match_all('/"[^"]*"|\S+/', $arg, $matches);
        foreach ($matches[0] as $match) {
            $format = '%s';

            if (strpos($match, '"') !== 0) {
                /* unquoted string with $match and $format as is */
            } elseif (strlen($match) >= 2) {
                /* quoted string only */
                $match = substr($match, 1, -1);
                $format = '"%s"';
            } else {
                /* hard pass worst case */
                unset($args[$id]);
                continue 2;
            }

            /* sanitize the arguments now so scanning is possible on return */
            $ret['args'][] = rtrim(interfaces_dhcp_safe('%s', $match), PHP_EOL);
            $ret['frmt'][] = $format;
        }

        $args[$id] = $ret;
    }

    return $args;
}

function interface_dhcp_configure($interface = 'wan')
{
    $wancfg = config_read_array('interfaces', $interface, false);
    if (empty($wancfg)) {
        log_msg("interface_dhcp_configure: '{$interface}' does not have a configuration.", LOG_ERR);
        return;
    }

    $device = $wancfg['if'];

    killbypid("/var/run/dhclient.{$device}.pid");

    $conf  = interfaces_dhcp_safe('interface "%s" {', $device);
    $conf .= interfaces_dhcp_safe('  timeout 60;');
    $conf .= interfaces_dhcp_safe('  retry 15;');
    $conf .= interfaces_dhcp_safe('  select-timeout 0;');
    $conf .= interfaces_dhcp_safe('  initial-interval 1;');
    $conf .= interfaces_dhcp_safe('  send dhcp-client-identifier "%s";', $wancfg['dhcphostname'] ?? '', !empty($wancfg['dhcphostname']));
    $conf .= interfaces_dhcp_safe('  send host-name "%s";', $wancfg['dhcphostname'] ?? '', !empty($wancfg['dhcphostname']));
    $conf .= interfaces_dhcp_safe('  script "%s";', '/usr/local/opnsense/scripts/interfaces/dhclient-script');
    $conf .= interfaces_dhcp_safe('  supersede interface-mtu %s;', 0, empty($wancfg['dhcphonourmtu']));
    $conf .= interfaces_dhcp_safe('  reject %s;', $wancfg['dhcprejectfrom'] ?? '', !empty($wancfg['dhcprejectfrom']));
    $conf .= interfaces_dhcp_safe('  vlan-pcp %s;', $wancfg['dhcpvlanprio'] ?? '', isset($wancfg['dhcpvlanprio']));
    foreach (['dhcp_send_options' => 'send' , 'dhcp_request_options' => 'request'] as $prop => $tag) {
        if (!empty($wancfg[$prop])) {
            foreach (explode("\n", $wancfg[$prop]) as $line) {
                $option = interfaces_dhcp_split($line)[0]; /* only one per line */
                $conf .= interfaces_dhcp_safe(sprintf('  %s %s;', $tag, implode(' ', $option['frmt'])), $option['args']);
            }
        }
    }
    $conf .= interfaces_dhcp_safe('}');

    // DHCP Config File Advanced
    if (!empty($wancfg['adv_dhcp_config_advanced'])) {
        $conf = DHCP_Config_File_Advanced($interface, $wancfg, $device);
    }

    if (!empty($wancfg['alias-address']) && is_ipaddr($wancfg['alias-address'])) {
        $conf .= interfaces_dhcp_safe('alias {');
        $conf .= interfaces_dhcp_safe('  interface "%s";', $device);
        $conf .= interfaces_dhcp_safe('  fixed-address %s;', $wancfg['alias-address']);
        $conf .= interfaces_dhcp_safe('  option subnet-mask %s;', gen_subnet_mask($wancfg['alias-subnet']));
        $conf .= interfaces_dhcp_safe('}');
    }

    // DHCP Config File Override
    if (!empty($wancfg['adv_dhcp_config_file_override'])) {
        $dhclientfile = $wancfg['adv_dhcp_config_file_override_path'];
        if (file_exists($dhclientfile)) {
            $conf = file_get_contents($dhclientfile);
            $conf = DHCP_Config_File_Substitutions($wancfg, $device, $conf);
        } else {
            log_msg("DHCP config file override does not exist: '{$dhclientfile}'", LOG_ERR);
        }
    }

    file_safe("/var/etc/dhclient.{$device}.conf", $conf);

    legacy_interface_flags($device, 'up');

    mwexecfb(
        '/sbin/dhclient -d -c %s -p %s %s',
        [
            "/var/etc/dhclient.{$device}.conf",
            "/var/run/dhclient-.{$device}.pid",
            $device,
        ],
        [
            'pidfile' => "/var/run/dhclient.{$device}.pid",
            'restart' => '10',
        ]
    );
}

function DHCP_Config_File_Advanced($interface, $wancfg, $wanif)
{
    $pt_mapping = [
        'adv_dhcp_pt_backoff_cutoff' => 'backoff-cutoff',
        'adv_dhcp_pt_initial_interval' => 'initial-interval',
        'adv_dhcp_pt_reboot' => 'reboot',
        'adv_dhcp_pt_retry' => 'retry',
        'adv_dhcp_pt_select_timeout' => 'select-timeout',
        'adv_dhcp_pt_timeout' => 'timeout',
    ];

    $conf  = interfaces_dhcp_safe('interface "%s" {', $wanif);
    $conf .= interfaces_dhcp_safe('  # timing values');
    foreach ($pt_mapping as $pt_field => $pt_keyword) {
        $conf .= interfaces_dhcp_safe('  %s %s;', [$pt_keyword, $wancfg[$pt_field]], $wancfg[$pt_field] != '');
    }
    $conf .= interfaces_dhcp_safe('  # custom options');
    $conf .= interfaces_dhcp_safe('  request %s;', $wancfg['adv_dhcp_request_options'] ?? '', $wancfg['adv_dhcp_request_options'] != '');
    $conf .= interfaces_dhcp_safe('  require %s;', $wancfg['adv_dhcp_required_options'] ?? '', $wancfg['adv_dhcp_required_options'] != '');
    foreach (interfaces_dhcp_split($wancfg['adv_dhcp_send_options'] ?? '') as $option) {
        $conf .= interfaces_dhcp_safe(sprintf('  send %s;', implode(' ', $option['frmt'])), $option['args']);
    }
    foreach (interfaces_dhcp_split($wancfg['adv_dhcp_option_modifiers'] ?? '') as $option) {
        /*
         * Documentation says 'default', 'supersede', 'prepend',
         * 'append' only but has been abused since forever, e.g.
         * https://github.com/opnsense/core/issues/3085 so for now
         * limit this to 'media' keyword causing special concern.
         *
         * Additional note: dhclient parses keywords case-insensitive.
         */
        $conf .= interfaces_dhcp_safe(sprintf('  %s;', implode(' ', $option['frmt'])), $option['args'], !in_array('media', array_map('strtolower', $option['args'])));
    }
    $conf .= interfaces_dhcp_safe('  # standard settings');
    $conf .= interfaces_dhcp_safe('  send host-name "%s";', $wancfg['dhcphostname'], !empty($wancfg['dhcphostname']));
    $conf .= interfaces_dhcp_safe('  script "%s";', '/usr/local/opnsense/scripts/interfaces/dhclient-script');
    $conf .= interfaces_dhcp_safe('  supersede interface-mtu %s;', 0, empty($wancfg['dhcphonourmtu']));
    $conf .= interfaces_dhcp_safe('  reject %s;', $wancfg['dhcprejectfrom'], !empty($wancfg['dhcprejectfrom']));
    $conf .= interfaces_dhcp_safe('  vlan-pcp %s;', $wancfg['dhcpvlanprio'] ?? '', isset($wancfg['dhcpvlanprio']));
    $conf .= interfaces_dhcp_safe('}');

    return DHCP_Config_File_Substitutions($wancfg, $wanif, $conf);
}

function DHCP_Config_File_Substitutions($wancfg, $wanif, $dhclientconf)
{
    /* Apply Interface Substitutions */
    $dhclientconf = str_replace("{interface}", "{$wanif}", $dhclientconf);

    /* Apply Hostname Substitutions */
    $dhclientconf = str_replace("{hostname}", $wancfg['dhcphostname'], $dhclientconf);

    /* Arrays of MAC Address Types, Cases, Delimiters */
    /* ASCII or HEX, Upper or Lower Case, Various Delimiters (none, space, colon, hyphen, period) */
    $various_mac_types      = ['mac_addr_ascii', 'mac_addr_hex'];
    $various_mac_cases      = ['U', 'L'];
    $various_mac_delimiters = ['', ' ', ':', '-', '.'];

    /* Apply MAC Address Substitutions */
    foreach ($various_mac_types as $various_mac_type) {
        foreach ($various_mac_cases as $various_mac_case) {
            foreach ($various_mac_delimiters as $various_mac_delimiter) {
                $res = stripos($dhclientconf, $various_mac_type . $various_mac_case . $various_mac_delimiter);
                if ($res !== false) {
                    /* Get MAC Address as ASCII String With Colon (:) Celimiters */
                    if ("$various_mac_case" == "U") {
                        $dhcpclientconf_mac = strtoupper(get_interface_mac($wanif));
                    }
                    if ("$various_mac_case" == "L") {
                        $dhcpclientconf_mac = strtolower(get_interface_mac($wanif));
                    }

                    if ("$various_mac_type" == "mac_addr_hex") {
                        /* Convert MAC ascii string to HEX with colon (:) delimiters. */
                        $dhcpclientconf_mac = str_replace(":", "", $dhcpclientconf_mac);
                        $dhcpclientconf_mac_hex = "";
                        $delimiter = "";
                        for ($i = 0; $i < strlen($dhcpclientconf_mac); $i++) {
                            $dhcpclientconf_mac_hex .= $delimiter . bin2hex($dhcpclientconf_mac[$i]);
                            $delimiter = ":";
                        }
                        $dhcpclientconf_mac = $dhcpclientconf_mac_hex;
                    }

                    /* MAC Address Delimiter Substitutions */
                    $dhcpclientconf_mac = str_replace(":", $various_mac_delimiter, $dhcpclientconf_mac);

                    /* Apply MAC Address Substitutions */
                    $dhclientconf = str_replace("{" . $various_mac_type . $various_mac_case . $various_mac_delimiter . "}", $dhcpclientconf_mac, $dhclientconf);
                }
            }
        }
    }

    return $dhclientconf;
}

/* convert fxp0 -> wan, etc. */
function convert_real_interface_to_friendly_interface_name($interface = 'wan')
{
    // search direct
    $all_interfaces = legacy_config_get_interfaces();
    foreach ($all_interfaces as $ifname => $ifcfg) {
        if ($ifname == $interface || $ifcfg['if'] == $interface) {
            return $ifname;
        }
    }

    // search related
    foreach (array_keys($all_interfaces) as $ifname) {
        if (get_real_interface($ifname) == $interface) {
            return $ifname;
        }
    }

    if ($interface == 'enc0') {
        return 'IPsec';
    }

    return '';
}

function convert_friendly_interface_to_friendly_descr($interface)
{
    global $config;

    $ifdesc = $interface;

    switch ($interface) {
        case 'l2tp':
            $ifdesc = 'L2TP';
            break;
        case 'pppoe':
            $ifdesc = 'PPPoE';
            break;
        case 'openvpn':
            /* XXX practically unneeded as we are rendering virtual interfaces to the config */
            $ifdesc = 'OpenVPN';
            break;
        case 'enc0':
        case 'ipsec':
        case 'IPsec':
            /* XXX practically unneeded as we are rendering virtual interfaces to the config */
            /* XXX it should also be noted that 'enc0' is the only proper way for this lookup */
            $ifdesc = 'IPsec';
            break;
        default:
            if (isset($config['interfaces'][$interface])) {
                return !empty($config['interfaces'][$interface]['descr']) ?
                    $config['interfaces'][$interface]['descr'] : strtoupper($interface);
            } elseif (strstr($interface, '_vip')) {
                foreach (config_read_array('virtualip', 'vip', false) as $vip) {
                    if ($vip['mode'] == 'carp') {
                        if ($interface == "{$vip['interface']}_vip{$vip['vhid']}") {
                            return "{$vip['descr']} ({$vip['subnet']})";
                        }
                    }
                }
            } else {
                foreach (legacy_config_get_interfaces(['virtual' => false]) as $if => $ifcfg) {
                    if ($if == $interface || $ifcfg['descr'] == $interface) {
                        return $ifcfg['ifdescr'];
                    }
                }
            }
            break;
    }

    return $ifdesc;
}

function interface_parent_devices($device)
{
    $parents = [];

    if (interfaces_vlan_match($device)) {
        foreach (config_read_array('vlans', 'vlan', false) as $vlan) {
            if ($device == $vlan['vlanif']) {
                $parents[] = $vlan['if'];
                break;
            }
        }
    } elseif (str_starts_with($device, 'bridge')) {
        foreach (config_read_array('bridges', 'bridged', false) as $bridge) {
            if ($device == $bridge['bridgeif']) {
                foreach (explode(',', $bridge['members'] ?? '') as $member) {
                    /* XXX bridge stores members as configured interfaces */
                    $parents[] = get_real_interface($member);
                }
                break;
            }
        }
    } elseif (str_starts_with($device, 'lagg')) {
        foreach (config_read_array('laggs', 'lagg', false) as $lagg) {
            if ($device == $lagg['laggif']) {
                foreach (explode(',', $lagg['members']) as $member) {
                    $parents[] = $member;
                }
                break;
            }
        }
    } else {
        foreach (interface_ppps_hardware($device) as $parent) {
            $parents[] = $parent;
        }
    }

    return $parents;
}

function interfaces_wlan_base($wlif)
{
    if (!strstr($wlif, '_wlan')) {
        return $wlif;
    } else {
        return substr($wlif, 0, stripos($wlif, '_wlan'));
    }
}

function get_interface_number_track6($wanif, $targetif)
{
    $list = link_interface_to_track6($wanif);
    $number = 0;

    foreach (array_keys($list) as $lanif) {
        if ($lanif == $targetif) {
            return $number;
        }
        $number += 1;
    }

    /* if we fail give backwards-compat */
    return 0;
}

function link_interface_to_track6($wanif, $update = false)
{
    $list = [];

    if (empty($wanif)) {
        return $list;
    }

    $wancfg = config_read_array('interfaces', $wanif, false);

    if (!isset($wancfg['enable']) || empty($wancfg['ipaddrv6'])) {
        return $list;
    }

    foreach (legacy_config_get_interfaces(['virtual' => false]) as $lanif => $lancfg) {
        if (!isset($lancfg['enable']) || empty($lancfg['ipaddrv6'])) {
            continue;
        }

        if (in_array($lancfg['ipaddrv6'], ['idassoc6', 'track6']) && $lancfg['track6-interface'] == $wanif) {
            $list[$lanif] = $lancfg;
        }
    }

    if ($update) {
        foreach ($list as $lanif => $lancfg) {
            interface_track6_configure($lanif, $lancfg);
        }

        if (count($list)) {
            plugins_configure('dhcp', false, ['inet6']);
        }
    }

    return $list;
}

function interfaces_restart_by_device($verbose, $devices, $reconfigure = true)
{
    $restartifs = [];

    foreach (legacy_config_get_interfaces(['enable' => true, 'virtual' => false]) as $ifname => $ifparent) {
        foreach ($devices as $device) {
            if ($ifparent['if'] == $device) {
                $restartifs[$ifname] = 1;
            }
        }
    }

    if ($reconfigure) {
        foreach (array_keys($restartifs) as $ifname) {
            interface_configure($verbose, $ifname);
        }
    }

    system_routing_configure($verbose, array_keys($restartifs));
}

function link_interface_to_bridge($interface, $attach_device = null, $ifconfig_details = [/* must be set for attach to work */])
{
    foreach (config_read_array('bridges', 'bridged', false) as $bridge) {
        if (!in_array($interface, explode(',', $bridge['members'] ?? ''))) {
            continue;
        }

        if ($attach_device) {
            if (empty($ifconfig_details[$bridge['bridgeif']])) {
                log_msg("Device {$attach_device} cannot be added to non-existent {$bridge['bridgeif']}, skipping now.");
                break;
            } elseif (empty($ifconfig_details[$attach_device])) {
                log_msg("Device {$attach_device} was not found so it cannot be added to {$bridge['bridgeif']}, skipping now.");
                break;
            }

            _interfaces_hardware($attach_device);

            /*
             * The MTU of the first member interface to be added is used as the bridge
             * MTU.  All additional members are required to have exactly the same MTU
             * value.
             */
            if ($ifconfig_details[$bridge['bridgeif']]['mtu'] != $ifconfig_details[$attach_device]['mtu']) {
                legacy_interface_mtu($attach_device, $ifconfig_details[$bridge['bridgeif']]['mtu']);
            }

            legacy_interface_flags($attach_device, 'up');
            legacy_bridge_member($bridge['bridgeif'], $attach_device);
        }

        return $bridge['bridgeif'];
    }

    return null;
}

function link_interface_to_gre($interface, $update = false, $family = null)
{
    $result = [];

    foreach (config_read_array('gres', 'gre', false) as $gre) {
        $parent = explode('_vip', $gre['if'])[0];
        if (is_ipaddr($parent)) {
            foreach (config_read_array('virtualip', 'vip', false) as $vip) {
                if ($vip['mode'] == 'ipalias' && $vip['subnet'] == $parent) {
                    $parent = $vip['interface'];
                    break;
                }
            }
        }

        if ($parent != $interface) {
            continue;
        } elseif ($family == 4 && !is_ipaddrv4($gre['remote-addr'])) {
            continue;
        } elseif ($family == 6 && !is_ipaddrv6($gre['remote-addr'])) {
            continue;
        }

        if ($update && empty(_interfaces_gre_configure($gre))) {
            /* only return the ones that did configure correctly */
            continue;
        }

        /* callers are only concerned with the resulting device names */
        $result[] = $gre['greif'];
    }

    return $result;
}

function link_interface_to_gif($interface, $update = false, $family = null)
{
    $result = [];

    foreach (config_read_array('gifs', 'gif', false) as $gif) {
        if (explode('_vip', $gif['if'])[0] != $interface) {
            continue;
        } elseif ($family == 4 && !is_ipaddrv4($gif['remote-addr'])) {
            continue;
        } elseif ($family == 6 && !is_ipaddrv6($gif['remote-addr'])) {
            continue;
        }

        if ($update && empty(_interfaces_gif_configure($gif))) {
            /* only return the ones that did configure correctly */
            continue;
        }

        /* callers are only concerned with the resulting device names */
        $result[] = $gif['gifif'];
    }

    return $result;
}

function get_interface_ip($interface, $ifconfig_details = null)
{
    if (is_ipaddrv4($interface)) {
        return $interface;
    }

    if (strstr($interface, '_vip')) {
        foreach (config_read_array('virtualip', 'vip', false) as $vip) {
            if ($vip['mode'] == 'carp') {
                if ($interface == "{$vip['interface']}_vip{$vip['vhid']}" && is_ipaddrv4($vip['subnet'])) {
                    return $vip['subnet'];
                }
            }
        }
    }

    list ($ip) = interfaces_primary_address($interface, $ifconfig_details);

    return $ip;
}

function get_interface_ipv6($interface, $ifconfig_details = null, $mode = 'primary')
{
    if (is_ipaddrv6($interface)) {
        return $interface;
    }

    if (strstr($interface, '_vip')) {
        foreach (config_read_array('virtualip', 'vip', false) as $vip) {
            if ($vip['mode'] == 'carp') {
                if ($interface == "{$vip['interface']}_vip{$vip['vhid']}" && is_ipaddrv6($vip['subnet'])) {
                    return $vip['subnet'];
                }
            }
        }
    }

    switch ($mode) {
        case 'routed':
            list ($ipv6) = interfaces_routed_address6($interface, $ifconfig_details);
            break;
        case 'scoped':
            list ($ipv6) = interfaces_scoped_address6($interface, $ifconfig_details);
            break;
        case 'primary':
        default:
            list ($ipv6) = interfaces_primary_address6($interface, $ifconfig_details);
            break;
    }

    return $ipv6;
}

function get_interface_mac($interface, $ifconfig_details = null)
{
    $intf_details = [];

    if (empty($ifconfig_details)) {
        $intf_details = legacy_interface_details($interface);
    } elseif (!empty($ifconfig_details[$interface])) {
        $intf_details = $ifconfig_details[$interface];
    }

    return $intf_details['macaddr'];
}

function interfaces_neighbors_configure($interface, $ifconfig_details = null)
{
    $ifcfg = config_read_array('interfaces', $interface, false);

    if (empty($ifcfg['if']) || !isset($ifcfg['enable'])) {
        return;
    }

    _interfaces_neighbors_configure($ifcfg['if'], $ifconfig_details);
}

function _interfaces_neighbors_configure($device = null, $ifconfig_details = null)
{
    $subnets = [];

    if (!empty($device)) {
        if (empty($ifconfig_details) || empty($ifconfig_details[$device])) {
            /* when called with an interface, require $ifconfig_details being passed */
            return;
        }
        foreach (['ipv4', 'ipv6'] as $proto) {
            if (!empty($ifconfig_details[$device])) {
                foreach ($ifconfig_details[$device][$proto] as $item) {
                    $subnets[] = $item['ipaddr'] . '/' . $item['subnetbits'];
                }
            }
        }
    }

    $current_neightbors = [];
    foreach ((new \OPNsense\Interfaces\Neighbor())->neighbor->iterateItems() as $key => $node) {
        $found = empty($if);    /* unfiltered when no $if provided */
        foreach ($subnets as $subnet) {
            $found = ip_in_subnet((string)$node->ipaddress, $subnet);
            if ($found) {
                break;
            }
        }
        if ($found) {
            // IPv4 [arp] or IPv6 [ndp]
            if (strpos($node->ipaddress, ":") === false) {
                mwexecf('/usr/sbin/arp -s %s %s', [$node->ipaddress, $node->etheraddr]);
            } else {
                mwexecf('/usr/sbin/ndp -s %s %s', [$node->ipaddress, $node->etheraddr]);
            }
        }
        $current_neightbors[] = (string)$node->ipaddress;
    }

    /* persist accounted addresses, without a cleanup that would be all seen since last cleanup */
    $fobj = new \OPNsense\Core\FileObject('/tmp/interfaces_neighbors.json', 'a+');
    $current = $fobj->readJson() ?? [];
    $fobj->truncate(0)->writeJson(
        !empty($device) ? array_unique(array_merge($current_neightbors, $current)) : $current_neightbors
    );
    unset($fobj);
    /* only cleanup when applying all interfaces */
    if (empty($device) && is_array($current)) {
        foreach ($current as $item) {
            if (is_string($item) && is_ipaddr($item) && !in_array($item, $current_neightbors)) {
                if (strpos($item, ":") === false) {
                    mwexecf('/usr/sbin/arp -d %s', [$item]);
                } else {
                    mwexecf('/usr/sbin/ndp -d %s', [$item]);
                }
            }
        }
    }
}

/****f* legacy/is_ipaddr_configured
 * NAME
 *   is_ipaddr_configured
 * INPUTS
 *   IP Address to check.
 * RESULT
 *   returns true if the IP Address is
 *   configured and present on this device.
*/
function is_ipaddr_configured($ipaddr, $ignore_if = '')
{
    $if = get_real_interface($ignore_if);
    $interface_list_ips = get_configured_ip_addresses();

    if (empty($interface_list_ips[$ipaddr]) || $interface_list_ips[$ipaddr] == $if) {
        return false;
    } else {
        return true;
    }
}

function interfaces_addresses($interfaces, $as_subnet = false, $ifconfig_details = null)
{
    global $config;

    $ifcache = [];
    $devices = [];
    $result = [];

    if (!is_array($interfaces)) {
        $interfaces = [$interfaces];
    }

    foreach ($interfaces as $interface) {
        if (isset($config['interfaces'][$interface])) {
            if (($config['interfaces'][$interface]['type'] ?? '') == 'group' ||
                ($config['interfaces'][$interface]['if'] ?? '') == 'enc0') {
                continue;
            }
            foreach (['all', 'inet6'] as $family) {
                $tmpif = get_real_interface($interface, $family);
                $ifcache[$tmpif] = $interface;
                $devices[] = $tmpif;
            }
        } else {
            /* take interfaces as is */
            $devices[] = $interface;
        }
    }

    if (!count($devices)) {
        return $result;
    }

    $devices = array_unique($devices);
    if (!empty($ifconfig_details)) {
        $intf_details = $ifconfig_details;
    } else {
        $intf_details = count($devices) > 1 ? legacy_interfaces_details() : legacy_interfaces_details($devices[0]);
    }

    foreach ($devices as $device) {
        foreach (['ipv4', 'ipv6'] as $proto) {
            if (empty($intf_details[$device][$proto])) {
                continue;
            }
            foreach ($intf_details[$device][$proto] as $address) {
                if (empty($address['ipaddr'])) {
                    continue;
                }
                $scope = '';
                if (!empty($address['link-local'])) {
                    $scope = "%{$device}";
                }
                $suffix = '';
                if ($as_subnet) {
                    if (empty($address['subnetbits'])) {
                        continue;
                    }
                    $suffix = "/{$address['subnetbits']}";
                    $scope = '';
                }
                $key = "{$address['ipaddr']}{$scope}{$suffix}";
                $result[$key] = [
                    'address' => $address['ipaddr'],
                    'alias' => false,
                    'autoconf' => !empty($address['autoconf']),
                    'bind' => true,
                    'bits' => $address['subnetbits'],
                    'deprecated' => !empty($address['deprecated']),
                    'detached' => !empty($address['detached']),
                    'family' => $proto == 'ipv4' ? 'inet' : 'inet6',
                    'interface' => !empty($ifcache[$device]) ? $ifcache[$device] : null,
                    'key' => $key,
                    'lifetime' => ($proto == 'ipv6' ? $address['vltime'] : '0'),
                    'name' => $device,
                    'scope' => !empty($address['link-local']),
                    'tentative' => !empty($address['tentative']),
                    'unique' => ($proto == 'ipv4' || !empty($address['link-local'])) ? false : is_uniquelocal($address['ipaddr']),
                ];
            }
        }
    }

    foreach ($result as &$info) {
        foreach (config_read_array('virtualip', 'vip', false) as $vip) {
            if (empty($info['interface']) || $info['interface'] != $vip['interface']) {
                continue;
            }

            if ($vip['mode'] != 'ipalias' && $vip['mode'] != 'carp') {
                continue;
            }

            $match = false;

            if ($info['family'] == 'inet' && strpos($vip['subnet'], ':') === false) {
                $match = $vip['subnet'] == $info['address'];
            } elseif ($info['family'] == 'inet6' && strpos($vip['subnet'], ':') !== false) {
                /*
                 * Since we do not know what subnet value was given by user
                 * uncompress/compress to match correctly compressed system
                 * value.
                 */
                $match = Net_IPv6::compress(Net_IPv6::uncompress($vip['subnet'])) == $info['address'];
            }

            if (!$match) {
                continue;
            }

            $info['alias'] = true;

            if (!empty($vip['nobind'])) {
                $info['bind'] = false;
            }
        }
    }

    /* move ULAs to the bottom to prefer GUA addresses */
    uasort($result, function ($a, $b) {
        return $a['unique'] - $b['unique'];
    });

    return $result;
}

function interfaces_has_prefix_only($interface)
{
    $interfaces_a = config_read_array('interfaces', false);
    $ret = false;

    switch ($interfaces_a[$interface]['ipaddrv6'] ?? 'none') {
        case 'dhcp6':
            $ret = empty($interfaces_a[$interface]['adv_dhcp6_config_file_override']) &&
                ((!empty($interfaces_a[$interface]['adv_dhcp6_config_advanced']) &&
                empty($interfaces_a[$interface]['adv_dhcp6_id_assoc_statement_address_enable']) &&
                !isset($interfaces_a[$interface]['dhcp6-prefix-id'])) ||
                (isset($interfaces_a[$interface]['dhcp6prefixonly']) &&
                !isset($interfaces_a[$interface]['dhcp6-prefix-id'])));
            break;
        default:
            break;
    }

    return $ret;
}

function interfaces_primary_address($interface, $ifconfig_details = null)
{
    /* primary returns preferred local address according to configuration */
    $ifcfgip = $network = $subnetbits = $device = null;

    foreach (interfaces_addresses($interface, false, $ifconfig_details) as $addr) {
        if ($addr['family'] != 'inet') {
            continue;
        }

        /*
         * In IPv4 the strict ordering for addresses is ensured so that
         * we do include IP alias or CARP addresses.  If the need arises
         * to get to a "dynamic" primary address we could add another
         * argument for callers to enforce alias exclusion.
         */

        $network = gen_subnet($addr['address'], $addr['bits']) . "/{$addr['bits']}";
        $subnetbits = $addr['bits'];
        $ifcfgip = $addr['address'];
        $device = $addr['name'];
        break; /* all done */
    }

    return [ $ifcfgip, $network, $subnetbits, $device ];
}

function _interfaces_primary_address6($interface, $ifconfig_details = null, $allow_track = true, $link_local = false)
{
    $ifcfgipv6 = $networkv6 = $subnetbitsv6 = $devicev6 = null;

    if ($allow_track && !$link_local && interfaces_has_prefix_only($interface)) {
        /* extend the search scope for a non-NA mode to tracking interfaces */
        $interface = array_merge([$interface], array_keys(link_interface_to_track6($interface)));
    }

    $lifetime = 0;

    foreach (interfaces_addresses($interface, false, $ifconfig_details) as $addr) {
        /* XXX consider excluding 'autoconf', but only when it's not in SLAAC mode */
        if ($addr['family'] != 'inet6' || $addr['deprecated'] || $addr['detached'] || $addr['tentative'] || $addr['alias']) {
            continue;
        }

        if ($link_local && !$addr['scope']) {
            continue;
        } elseif (!$link_local && $addr['scope']) {
            continue;
        }

        /*
         * Lifetimes need to be checked now.  To avoid regressions with
         * previous behaviour enforce strict rules:
         *
         * 1. If the top address found has a non-zero lifetime,
         *    allow lifetime-based deferral and keep the highest lifetime
         *    address as a candidate.
         * 2. Go through the list sequentially and find the highest
         *    remaining liftime.  The idea is that the lifetimes are
         *    ascending when prefix with dhcp6c shifts although the code
         *    can skip all lover in-between lifetimes too.
         * 3. If a lifetime of 0 is encountered down the line use the
         *    previously found address.
         */
        if ($ifcfgipv6 == null && !$lifetime) {
            /* continue rule 1 */
            $lifetime = $addr['lifetime'];
        } elseif ($ifcfgipv6 != null && $lifetime) {
            if (!$addr['lifetime']) {
                /* rule 3 */
                break;
            }
            if ($addr['lifetime'] <= $lifetime) {
                /* continue rule 2 */
                continue;
            }
            /* continue rule 1 */
            $lifetime = $addr['lifetime'];
        } elseif ($ifcfgipv6 != null && !$lifetime) {
            /* end rule 1 */
            break;
        }

        $networkv6 = gen_subnetv6($addr['address'], $addr['bits']) . "/{$addr['bits']}";
        $subnetbitsv6 = $addr['bits'];
        $ifcfgipv6 = $addr['address'];
        if ($link_local) {
            $ifcfgipv6 .= "%{$addr['name']}";
        }
        $devicev6 = $addr['name'];
    }

    return [ $ifcfgipv6, $networkv6, $subnetbitsv6, $devicev6 ];
}

function interfaces_routed_address6($interface, $ifconfig_details = null)
{
   /* "routed" returns a non-link-local address only, possibly derived from tracking interfaces */
    return _interfaces_primary_address6($interface, $ifconfig_details, true, false);
}

function interfaces_scoped_address6($interface, $ifconfig_details = null)
{
    /* "scoped" returns own link-local address only */
    return _interfaces_primary_address6($interface, $ifconfig_details, false, true);
}

function interfaces_primary_address6($interface, $ifconfig_details = null)
{
    /* primary returns preferred local address according to configuration */
    $ifcfgipv6 = $networkv6 = $subnetbitsv6 = null;

    if (interfaces_has_prefix_only($interface)) {
        return _interfaces_primary_address6($interface, $ifconfig_details, false, true);
    }

    return _interfaces_primary_address6($interface, $ifconfig_details, false, false);
}

/*
 * This is specifically for rc.newwanip(v6) to merge configuration
 * items when the controller is locking (processing) our working file.
 */
function interfaces_merge_pending()
{
    $filename = \OPNsense\Interfaces\NetworkInterface::getTodoFilename();

    $fp = @fopen($filename, 're');
    if ($fp === false) {
        return;
    }

    $interfaces = &config_read_array('interfaces');

    if (!flock($fp, LOCK_EX | LOCK_NB)) {
        foreach (json_decode(fread($fp, filesize($filename)), true) ?? [] as $uuid => $work) {
            if ($work['pending_action'] == 'delete') {
                unset($interfaces[$uuid]);
            } else {
                $interfaces[$uuid] = $work['pending'];
            }
        }
    }

    fclose($fp);
}
