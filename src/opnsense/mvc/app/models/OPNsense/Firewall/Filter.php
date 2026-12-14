<?php

/*
 * Copyright (C) 2020 Deciso B.V.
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

namespace OPNsense\Firewall;

use OPNsense\Core\Config;
use OPNsense\Base\Messages\Message;
use OPNsense\Base\BaseModel;
use OPNsense\Firewall\Util;
use OPNsense\TrafficShaper\TrafficShaper;

class Filter extends BaseModel
{
    /**
     * @inheritDoc
     */
    public function performValidation($validateFullModel = false)
    {
        $dntargets = (new TrafficShaper())->fetchAllTargets();
        $config = Config::getInstance()->object();
        $port_protos = ['TCP', 'UDP', 'TCP/UDP'];
        // standard model validations
        $messages = parent::performValidation($validateFullModel);
        $settings = $this->settings;
        if ($settings->filter->syncookies->isEqual('adaptive')) {
            if (
                $settings->filter->syncookies_adaptive_start->isEmpty() ||
                $settings->filter->syncookies_adaptive_end->isEmpty()
            ) {
                $messages->appendMessage(new Message(
                    gettext("Syncookies adaptive values must be set together."),
                    $settings->filter->syncookies_adaptive_start->__reference
                ));
            } elseif (
                $settings->filter->syncookies_adaptive_start->asInt() <
                $settings->filter->syncookies_adaptive_end->asInt()
            ) {
                $messages->appendMessage(new Message(
                    gettext("Syncookies adaptive start must be higher than adaptive end."),
                    $settings->filter->syncookies_adaptive_start->__reference
                ));
            }
        }
        foreach ([$this->rules->rule, $this->snatrules->rule] as $rules) {
            foreach ($rules->iterateItems() as $rule) {
                if ($validateFullModel || $rule->isFieldChanged()) {
                    // port / protocol validation
                    if (!empty((string)$rule->source_port) && !in_array($rule->protocol, $port_protos)) {
                        $messages->appendMessage(new Message(
                            gettext("Source ports are only valid for tcp or udp type rules."),
                            $rule->source_port->__reference
                        ));
                    }
                    if (!empty((string)$rule->destination_port) && !in_array($rule->protocol, $port_protos)) {
                        $messages->appendMessage(new Message(
                            gettext("Destination ports are only valid for tcp or udp type rules."),
                            $rule->destination_port->__reference
                        ));
                    }
                    // validate protocol family
                    $dest_is_addr = Util::isSubnet($rule->destination_net) || Util::isIpAddress($rule->destination_net);
                    $dest_proto = strpos($rule->destination_net, ':') === false ? "inet" : "inet6";
                    if ($dest_is_addr && $dest_proto != $rule->ipprotocol) {
                        $messages->appendMessage(new Message(
                            gettext("Destination address type should match selected TCP/IP protocol version."),
                            $rule->destination_net->__reference
                        ));
                    }
                    $src_is_addr = Util::isSubnet($rule->source_net) || Util::isIpAddress($rule->source_net);
                    $src_proto = strpos($rule->source_net, ':') === false ? "inet" : "inet6";
                    if ($src_is_addr && $src_proto != $rule->ipprotocol) {
                        $messages->appendMessage(new Message(
                            gettext("Source address type should match selected TCP/IP protocol version."),
                            $rule->source_net->__reference
                        ));
                    }
                    // when multiple values are offered for source/destination, prevent "any" being used in combination
                    foreach (['source_net', 'destination_net'] as $fieldname) {
                        if (
                            strpos($rule->$fieldname, ',') !== false &&
                            in_array('any', explode(',', $rule->$fieldname))
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("Any can not be combined with other aliases"),
                                $rule->$fieldname->__reference
                            ));
                        }
                    }

                    if ($rule->icmptype && !$rule->icmptype->isEmpty() && !in_array($rule->protocol, ['ICMP'])) {
                        $messages->appendMessage(new Message(
                            gettext("Option only applies to ICMP packets"),
                            $rule->icmptype->__reference
                        ));
                    }

                    if ($rule->icmp6type && !$rule->icmp6type->isEmpty() && !in_array($rule->protocol, ['IPV6-ICMP'])) {
                        $messages->appendMessage(new Message(
                            gettext("Option only applies to IPV6-ICMP packets"),
                            $rule->icmp6type->__reference
                        ));
                    }

                    if (strpos($rule->source_net, ',') !== false && $rule->source_not == '1') {
                        $messages->appendMessage(new Message(
                            gettext("Inverting sources is only allowed for single targets to avoid mis-interpretations"),
                            $rule->source_not->__reference
                        ));
                    }
                    if (strpos($rule->destination_net, ',') !== false && $rule->destination_not == '1') {
                        $messages->appendMessage(new Message(
                            gettext("Inverting destinations is only allowed for single targets to avoid mis-interpretations"),
                            $rule->destination_not->__reference
                        ));
                    }

                    if (
                        !empty((string)$rule->interfacenot) && (
                        count(explode(',', $rule->interface)) != 1 || empty((string)$rule->interface)
                        )
                    ) {
                        $messages->appendMessage(new Message(
                            gettext("Inverting interfaces is only allowed for " .
                                "single targets to avoid mis-interpretations"),
                            $rule->interfacenot->__reference
                        ));
                    }
                    if (!in_array($rule->protocol, ['TCP', 'TCP/UDP'])) {
                        foreach (
                            [
                            'statetimeout', 'max-src-conn', 'tcpflags1', 'tcpflags2', 'tcpflags_any',
                            'max-src-conn-rate', 'max-src-conn-rates', 'overload'
                            ] as $fieldname
                        ) {
                            if (!empty((string)$rule->$fieldname)) {
                                $messages->appendMessage(new Message(
                                    gettext("Invalid option for other than TCP protocol choices."),
                                    $rule->$fieldname->__reference
                                ));
                            }
                        }
                    }

                    /* rule type specific rules (filter, snat) */
                    if ($rule->target !== null) {
                        // Additional source nat validations
                        if ($rule->target->getValue() === 'any') {
                            $messages->appendMessage(new Message(
                                gettext("Target address cannot be any."),
                                $rule->target->__reference
                            ));
                        }
                        $target_is_addr = Util::isSubnet($rule->target) || Util::isIpAddress($rule->target);
                        $target_proto = strpos($rule->target, ':') === false ? "inet" : "inet6";
                        if ($target_is_addr && $target_proto != $rule->ipprotocol) {
                            $messages->appendMessage(new Message(
                                gettext("Target address type should match selected TCP/IP protocol version."),
                                $rule->target->__reference
                            ));
                        }
                        $target_port = $rule->target_port->getValue();
                        if (!empty($target_port) && !in_array($rule->protocol, $port_protos)) {
                            $messages->appendMessage(new Message(
                                gettext("Target ports are only valid for tcp or udp type rules."),
                                $rule->target_port->__reference
                            ));
                        }
                        if (
                            !empty($target_port) &&
                            Util::isAlias($target_port) &&
                            count(Util::getPortAlias($target_port)) != 1
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("Target port aliases must resolve to exactly one port or port range."),
                                $rule->target_port->__reference
                            ));
                        }
                        if (!$rule->{'endpoint-independent'}->isEmpty() && !$rule->protocol->isEqual('UDP')) {
                            $messages->appendMessage(new Message(
                                gettext("Endpoint Independent NAT is only available for UDP."),
                                $rule->{'endpoint-independent'}->__reference
                            ));
                        }
                        if (
                            !$rule->poolopts_sourcehashkey->isEmpty() &&
                            !$rule->poolopts->isEqual('source-hash')
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("Source Hash Key is only valid for Source Hash type."),
                                $rule->poolopts_sourcehashkey->__reference
                            ));
                        }
                    } else {
                        // Additional filter validations
                        if (!$rule->{'received-on'}->isEmpty() && $rule->direction != 'out') {
                            $messages->appendMessage(new Message(
                                gettext("Received-on is only valid for out direction rules."),
                                $rule->{'received-on'}->__reference
                            ));
                        }
                        if (
                            !$rule->{'received-on-not'}->isEmpty() && (
                                count(explode(',', $rule->{'received-on'})) != 1 ||
                                $rule->{'received-on'}->isEmpty()
                            )
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("Inverting received-on interfaces is only allowed for " .
                                    "single targets to avoid mis-interpretations"),
                                $rule->{'received-on-not'}->__reference
                            ));
                        }
                        if (empty((string)$rule->max) && ($rule->adaptivestart == '0' || $rule->adaptiveend == '0')) {
                            $messages->appendMessage(new Message(
                                gettext("Disabling adaptive timeouts is only supported in " .
                                    "combination with a configured maximum number of states for the same rule."),
                                $rule->max->__reference
                            ));
                        } elseif ($rule->adaptivestart == '0' xor $rule->adaptiveend == '0') {
                            $messages->appendMessage(new Message(
                                gettext("Adaptive timeouts must be disabled together."),
                                $rule->adaptivestart->__reference
                            ));
                        } elseif (!empty((string)$rule->adaptivestart) xor !empty((string)$rule->adaptiveend)) {
                            $messages->appendMessage(new Message(
                                gettext("The adaptive timeouts values must be set together."),
                                $rule->adaptivestart->__reference
                            ));
                        } elseif (
                            !$rule->max->isEmpty() && !$rule->adaptiveend->isEmpty() &&
                            $rule->max->asInt() > $rule->adaptiveend->asInt()
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("The value of adaptive.end must be greater than the Max states value."),
                                $rule->adaptiveend->__reference
                            ));
                        } elseif (
                            !$rule->adaptivestart->isEmpty() && !$rule->adaptiveend->isEmpty() &&
                            $rule->adaptivestart->asInt() > $rule->adaptiveend->asInt()
                        ) {
                            $messages->appendMessage(new Message(
                                gettext("The value of adaptive.end must be greater than adaptive.start value."),
                                $rule->adaptiveend->__reference
                            ));
                        }
                        if ($rule->statetype == 'none') {
                            foreach (
                                [
                                'statetimeout', 'max', 'max-src-states', 'max-src-nodes', 'adaptivestart', 'adaptiveend',
                                'max-src-conn'
                                ] as $fieldname
                            ) {
                                if (!empty((string)$rule->$fieldname)) {
                                    $messages->appendMessage(new Message(
                                        gettext("Invalid option when statetype is none."),
                                        $rule->$fieldname->__reference
                                    ));
                                }
                            }
                        }

                        if (!empty((string)$rule->{'max-src-conn-rate'}) xor !empty((string)$rule->{'max-src-conn-rates'})) {
                            $tmp = empty((string)$rule->{'max-src-conn-rate'}) ? 'max-src-conn-rate' : 'max-src-conn-rates';
                            $messages->appendMessage(new Message(
                                gettext("Need to specify both a number of connections and a time interval."),
                                $rule->$tmp->__reference
                            ));
                        }

                        if (!empty((string)$rule->tcpflags1) && empty((string)$rule->tcpflags2)) {
                            $messages->appendMessage(new Message(
                                gettext("If you specify TCP flags that should be set " .
                                    "you should specify out of which flags as well."),
                                $rule->tcpflags2->__reference
                            ));
                        }

                        if (!$rule->tcpflags1->isEmpty() && !$rule->tcpflags2->isEmpty() && !$rule->tcpflags_any->isEmpty()) {
                            $messages->appendMessage(new Message(
                                gettext("If you select any TCP flags, you cannot also select specific ones."),
                                $rule->tcpflags_any->__reference
                            ));
                        }

                        if ((string)$rule->{'set-prio'} == '' && (string)$rule->{'set-prio-low'} != '') {
                            $messages->appendMessage(new Message(
                                gettext("Set priority for low latency and acknowledgements " .
                                    "requires a set priority for normal packets."),
                                $rule->{'set-prio-low'}->__reference
                            ));
                        }
                        if (!empty((string)$rule->shaper1) || !empty((string)$rule->shaper2)) {
                            if (!empty((string)$rule->shaper2) && empty((string)$rule->shaper1)) {
                                $messages->appendMessage(new Message(
                                    gettext("A shaper is required when configuring one in the reverse direction."),
                                    $rule->shaper2->__reference
                                ));
                            } elseif (!empty((string)$rule->shaper2)) {
                                $tmp1 = $dntargets[(string)$rule->shaper1] ?? ['type' => '-'];
                                $tmp2 = $dntargets[(string)$rule->shaper2] ?? ['type' => '-'];
                                if ($tmp1['type'] != $tmp2['type']) {
                                    $messages->appendMessage(new Message(
                                        gettext("Pipes and queues can not be combined."),
                                        $rule->shaper2->__reference
                                    ));
                                }
                            }
                        }
                        if (!$rule->{'divert-to'}->isEmpty() && $rule->action != 'pass') {
                            $messages->appendMessage(new Message(
                                gettext("Divert-to is only valid for pass rules."),
                                $rule->{'divert-to'}->__reference
                            ));
                        }
                        if (!$rule->gateway->isEmpty() && !$rule->replyto->isEmpty()) {
                            $messages->appendMessage(new Message(
                                gettext('You can not assign a reply-to destination to a rule that uses a gateway.'),
                                $rule->replyto->__reference
                            ));
                        } elseif (!$rule->replyto->isEmpty() && $rule->direction->isEqual('any')) {
                            $messages->appendMessage(new Message(
                                gettext('Direction must be explicit with rules that specify routing.'),
                                $rule->replyto->__reference
                            ));
                        }
                        if (!$rule->gateway->isEmpty() && $rule->direction->isEqual('any')) {
                            $messages->appendMessage(new Message(
                                gettext('Direction must be explicit with rules that specify routing.'),
                                $rule->gateway->__reference
                            ));
                        }
                    }
                }
            }
        }

        foreach ($this->npt->rule->iterateItems() as $rule) {
            if ($validateFullModel || $rule->isFieldChanged()) {
                /* DHCPv6 uses a delegated prefix assigned to the associated interface, which may be the rule interface itself. */
                if ($config->interfaces->{$rule->interface}->ipaddrv6 == 'dhcp6') {
                    if ($rule->trackif->isEmpty()) {
                        if ($rule->destination_net->isEmpty()) {
                            $messages->appendMessage(new Message(
                                gettext('An associated interface is required when the external prefix is empty in DHCPv6 mode.'),
                                $rule->trackif->__reference
                            ));
                        }
                    } elseif (!$rule->destination_net->isEmpty()) {
                        $messages->appendMessage(new Message(
                            gettext('A track interface is only allowed without an external prefix.'),
                            $rule->trackif->__reference
                        ));
                    } elseif ($rule->trackif->isEqual($rule->interface) && !strlen($config->interfaces->{$rule->interface}->{'dhcp6-prefix-id'})) {
                        $messages->appendMessage(new Message(
                            gettext('The rule interface requires a prefix ID for association.'),
                            $rule->trackif->__reference
                        ));
                    } elseif (
                        !$rule->trackif->isEqual($rule->interface) && (empty($config->interfaces->{$rule->trackif}->{'track6-interface'}) ||
                        !$rule->interface->isEqual($config->interfaces->{$rule->trackif}->{'track6-interface'}))
                    ) {
                        $messages->appendMessage(new Message(
                            gettext('This interface is not associated with the current rule interface.'),
                            $rule->trackif->__reference
                        ));
                    }
                /* SLAAC uses the rule interface's on-link prefix and needs an NDP proxy for translated addresses. */
                } elseif ($config->interfaces->{$rule->interface}->ipaddrv6 == 'slaac') {
                    if (!$rule->trackif->isEmpty()) {
                        $messages->appendMessage(new Message(
                            gettext('An associated interface cannot be used in SLAAC mode.'),
                            $rule->trackif->__reference
                        ));
                    }
                /* XXX: Theoretically a static IPv6 configuration would also be valid branch here */
                } elseif (!$rule->trackif->isEmpty() || $rule->destination_net->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('The rule interface must be in DHCPv6 or SLAAC mode.'),
                        $rule->trackif->__reference
                    ));
                }

                if (!$rule->destination_net->isEmpty() && !$rule->source_net->isEmpty()) {
                    /* defaults to /128 */
                    $dparts = explode('/', $rule->destination_net->getValue() . '/128');
                    $sparts = explode('/', $rule->source_net->getValue() . '/128');
                    if ($dparts[1] != $sparts[1]) {
                        $messages->appendMessage(new Message(
                            gettext("External subnet should match internal subnet."),
                            $rule->destination_net->__reference
                        ));
                    }
                }
            }
        }
        /* 1 to 1 mappings */
        foreach ($this->onetoone->rule->iterateItems() as $rule) {
            if ($validateFullModel || $rule->isFieldChanged()) {
                $ipprotos = [];
                $subnets = [];
                foreach (['source_net', 'destination_net', 'external'] as $fieldname) {
                    $subnets[$fieldname] = null;
                    if (Util::isSubnet($rule->$fieldname) || Util::isIpAddress($rule->$fieldname)) {
                        $ipprotos[$fieldname] = strpos($rule->$fieldname, ':') === false ? "inet" : "inet6";
                        $subnet_default = $ipprotos[$fieldname] == 'inet' ? '32' : '128';
                        $subnets[$fieldname] = explode('/', $rule->$fieldname . '/' . $subnet_default)[1];
                    }
                }
                if (count(array_unique(array_values($ipprotos))) > 1) {
                    foreach (array_keys($ipprotos) as $fieldname) {
                        $messages->appendMessage(new Message(
                            gettext("IP protocol families should match."),
                            $rule->$fieldname->__reference
                        ));
                    }
                }

                if ($rule->type == 'binat' && !empty((string)$rule->enabled)) {
                    /* binat rules are more strict,  when not enabled, we may skip the validations to ease migration */
                    if (empty($ipprotos['source_net'])) {
                        $messages->appendMessage(new Message(
                            gettext("For BINAT rules only addresses or subnets are allowed."),
                            $rule->source_net->__reference
                        ));
                    } elseif ($subnets['external'] != $subnets['source_net']) {
                        $messages->appendMessage(new Message(
                            gettext("External subnet should match internal subnet."),
                            $rule->external->__reference
                        ));
                    }
                }
            }
        }
        return $messages;
    }

    public function hasSchedule()
    {
        foreach ($this->rules->rule->iterateItems() as $rule) {
            if (!$rule->sched->isEmpty() && !$rule->enabled->isEmpty()) {
                return true;
            }
        }
        $cfg = (\OPNsense\Core\Config::getInstance())->object();
        if (isset($cfg->filter->rule)) {
            foreach ($cfg->filter->children() as $tag => $rule) {
                if ($tag === 'rule' && !empty($rule->sched) && empty((string)$rule->disabled)) {
                    return true;
                }
            }
        }
        return false;
    }

    /**
     * Persist volatile SNAT model fields into legacy configuration nodes.
     */
    public function serializeToConfig($validateFullModel = false, $disable_validation = false)
    {
        $result = parent::serializeToConfig($validateFullModel, $disable_validation);
        $mode = $this->settings->nat->snat_mode->getValue();
        if ((string)Config::getInstance()->object()->nat->outbound->mode !== $mode) {
            /* SimpleXML will create the node when not there */
            Config::getInstance()->object()->nat->outbound->mode = $mode;
        }
        return $result;
    }
}
