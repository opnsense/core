<?php

/*
 * Copyright (C) 2023 Deciso B.V.
 * Copyright (C) 2021 Michael Muenz <m.muenz@gmail.com>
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

namespace OPNsense\Unbound;

use OPNsense\Base\BaseModel;
use OPNsense\Base\Messages\Message;
use OPNsense\Core\Backend;
use OPNsense\Core\Config;

class Unbound extends BaseModel
{
    private $aliasCache = null;

    public function performValidation($validateFullModel = false)
    {
        $messages = parent::performValidation($validateFullModel);

        if (
            $validateFullModel ||
            $this->general->enable_doh->isFieldChanged() ||
            $this->general->enable_dot->isFieldChanged() ||
            $this->general->enabled->isFieldChanged() ||
            $this->general->port->isFieldChanged() ||
            $this->general->port_doh->isFieldChanged() ||
            $this->general->port_dot->isFieldChanged() ||
            $this->general->dohdot_cert->isFieldChanged()
        ) {
            if (
                (!empty((string)$this->general->enable_doh) || !empty((string)$this->general->enable_dot)) &&
                $this->general->dohdot_cert->isEmpty()
            ) {
                $messages->appendMessage(new Message(
                    gettext('A certificate is required when DoH or DoT is enabled.'),
                    'general.dohdot_cert'
                ));
            }

            if (!empty((string)$this->general->enable_doh) || !empty((string)$this->general->enable_dot)) {
                $webgui = Config::getInstance()->object()->system->webgui;
                $webguiProtocol = (string)($webgui->protocol ?? '');
                $webguiPort = (string)($webgui->port ?? '');
                if ($webguiPort === '') {
                    $webguiPort = $webguiProtocol === 'https' ? '443' : '80';
                }

                $webguiPorts = [$webguiPort];
                if ($webguiProtocol === 'https' && !isset($webgui->disablehttpredirect)) {
                    $webguiPorts[] = '80';
                }

                if (
                    !empty((string)$this->general->enable_doh) &&
                    in_array((string)$this->general->port_doh, $webguiPorts, true)
                ) {
                    $messages->appendMessage(new Message(
                        gettext('The web GUI is currently using this port.'),
                        'general.port_doh'
                    ));
                }
                if (
                    !empty((string)$this->general->enable_dot) &&
                    in_array((string)$this->general->port_dot, $webguiPorts, true)
                ) {
                    $messages->appendMessage(new Message(
                        gettext('The web GUI is currently using this port.'),
                        'general.port_dot'
                    ));
                }
            }

            if (!empty((string)$this->general->enabled)) {
                $listenerPorts = [
                    [
                        'port' => (string)$this->general->port,
                        'reference' => 'general.port',
                    ],
                ];
                if (!empty((string)$this->general->enable_dot)) {
                    $listenerPorts[] = [
                        'port' => (string)$this->general->port_dot,
                        'reference' => 'general.port_dot',
                    ];
                }
                if (!empty((string)$this->general->enable_doh)) {
                    $listenerPorts[] = [
                        'port' => (string)$this->general->port_doh,
                        'reference' => 'general.port_doh',
                    ];
                }

                $seenPorts = [];
                foreach ($listenerPorts as $listener) {
                    if (isset($seenPorts[$listener['port']])) {
                        $messages->appendMessage(new Message(
                            gettext('This port is already used by another enabled Unbound listener.'),
                            $listener['reference']
                        ));
                    }
                    $seenPorts[$listener['port']] = true;
                }
            }
        }

        if (
            ($validateFullModel || $this->general->enabled->isFieldChanged() || $this->general->port->isFieldChanged()) &&
            !empty((string)$this->general->enabled)
        ) {
            foreach (json_decode((new Backend())->configdpRun('service list'), true) as $service) {
                if (empty($service['dns_ports'])) {
                    continue;
                }
                if (!is_array($service['dns_ports'])) {
                    syslog(LOG_ERR, sprintf('Service %s (%s) reported a faulty "dns_ports" entry.', $service['description'], $service['name']));
                    continue;
                }
                if ($service['name'] != 'unbound' && in_array((string)$this->general->port, $service['dns_ports'])) {
                    $messages->appendMessage(new Message(
                        sprintf(gettext('%s is currently using this port.'), $service['description']),
                        'general.' . $this->general->port->getInternalXMLTagName()
                    ));
                    break;
                }
            }
        }

        foreach ($this->dnsbl->blocklist->iterateItems() as $node) {
            if ($node->isFieldChanged() || $validateFullModel) {
                /* Extract all subnets (eg x.x.x.x/24 --> 24) and protocol families */
                $sizes = array_unique(
                    array_map(fn($x) => explode("/", $x)[1] ?? null, explode(",", $node->source_nets))
                );
                $ipproto = array_unique(
                    array_map(fn($x) => strpos($x, ':') === false ? 'inet' : 'inet6', explode(",", $node->source_nets))
                );
                if (count($sizes) > 1) {
                    $messages->appendMessage(new Message(
                        gettext('All offered networks should be equally sized to avoid overlaps.'),
                        $node->source_nets->__reference
                    ));
                }
                if (count($ipproto) > 1) {
                    $messages->appendMessage(new Message(
                        gettext('All offered networks should use the same IP protocol.'),
                        $node->source_nets->__reference
                    ));
                }
            }
        }
        foreach ($this->hosts->host->iterateItems() as $node) {
            if ($node->isFieldChanged() || $validateFullModel) {
                if (str_ends_with($node->hostname->getValue(), '.')) {
                    $messages->appendMessage(new Message(
                        gettext('A valid hostname must be specified.'),
                        $node->hostname->__reference
                    ));
                }
            }
        }

        return $messages;
    }

    public function getHostAliases($host = null)
    {
        if ($this->aliasCache === null) {
            $this->aliasCache = [];
            foreach ($this->aliases->alias->iterateItems() as $node) {
                $hostUUID = $node->host->getValue();
                if (!isset($this->aliasCache[$hostUUID])) {
                    $this->aliasCache[$hostUUID] = [];
                }

                $this->aliasCache[$hostUUID][] = $node;
            }
        }

        if ($host !== null) {
            return $this->aliasCache[$host] ?? [];
        }

        return $this->aliasCache;
    }
}
