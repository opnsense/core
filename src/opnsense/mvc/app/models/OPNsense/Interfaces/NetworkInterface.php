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

namespace OPNsense\Interfaces;

use OPNsense\Base\BaseModel;
use OPNsense\Base\FieldTypes\BooleanField;
use OPNsense\Base\Messages\Message;
use OPNsense\Base\UserException;
use OPNsense\Core\Backend;
use OPNsense\Core\Config;
use OPNsense\Core\FileObject;
use OPNsense\Routing\Gateways;

class NetworkInterface extends BaseModel
{
    private static $todo_filename = '/var/lib/php/tmp/interfaces.todo';

    /**
     * @param string $filename change target filename to ease testability
     */
    public static function setTodoFilename($filename)
    {
        self::$todo_filename = $filename;
    }

    /**
     * @return filename used for pending interface changes
     */
    public static function getTodoFilename()
    {
        return self::$todo_filename;
    }

    /**
     * @param array $payload data to store
     */
    private function store_if_todo($id, $payload)
    {
        $fobj = new FileObject(self::$todo_filename, 'a+', 0600, LOCK_EX);
        $data = $fobj->readJson() ?? [];
        $data[$id] = array_merge($data[$id] ?? [], $payload);
        $fobj->truncate(0)->writeJson($data);
    }

    /**
     * @return itterator yielding interface names and configuration
     */
    private function iterate_assignments()
    {
        foreach (Config::getInstance()->object()->interfaces->children() as $key => $intf) {
            if (!empty((string)$intf->virtual)) {
                continue;
            }
            yield $key => $intf;
        }
    }

    /**
     * fetch all todo items
     * @return array
     */
    public function get_if_todo()
    {
        if (is_file(self::$todo_filename)) {
            return (new FileObject(self::$todo_filename, 'r'))->readJson() ?? [];
        } else {
            return [];
        }
    }

    /**
     * remove todo file after processing
     */
    public function flush_todo()
    {
        if (is_file(self::$todo_filename)) {
            unlink(self::$todo_filename);
        }
    }

    /**
     * Merge configuration data in "in memory" model on construction
     */
    public function __construct($lazyload = false)
    {
        parent::__construct($lazyload);
        $iftodos = $this->get_if_todo();
        foreach ($this->iterate_assignments() as $key => $intf) {
            $iftodo = $iftodos[$key] ?? [];
            if (($iftodo['pending_action'] ?? '') == 'delete') {
                continue;
            }
            $node = $this->interface->add($key);
            $node->identifier = $key;
            $node->pending_action = $iftodo['pending_action'] ?? '';
            $data = !empty($iftodo['pending']) ? $iftodo['pending'] : [];
            if (empty($data)) {
                /* just copy all legacy formatted data in, we're only mapping what we need */
                foreach ($intf as $akey => $ifvalue) {
                    $data[$akey] = (string)$ifvalue;
                }
            }
            $node->fromLegacy($data); /* map the data */
        }
    }


    /**
     *  Account changes in config.xml when persisting, return "true" so callers know to flush to the configuration
     */
    public function serializeToConfig($validateFullModel = false, $disable_validation = false)
    {
        /* flush and annotate configuration */
        $interfaces = $this->interface->getNodeContent();
        $existing_ifnames = [];

        /* mark pending actions as we need to wait for "apply" in order to persist them */
        foreach ($this->iterate_assignments() as $key => $intf) {
            $changed = false;

            if (!isset($interfaces[$key])) {
                $this->store_if_todo($key, ['pending_action' => 'delete']);
                continue;
            }

            /* proactively save the fields that have no direct influence on operation */
            foreach (['descr', 'lock'] as $ignore) {
                $intf->$ignore = $interfaces[$key][$ignore];
            }

            /* compare config on an unsanitized copy to figure out actual changes */
            foreach ($this->interface->$key->toLegacy(false) as $prop => $value) {
                if (
                    in_array($prop, ['dhcp6-ia-pd-len', 'dhcp6_norequest_dns', 'disablevlanhwfilter']) &&
                    !isset($intf->$prop)
                ) {
                    /* legacy keys which are omitted when set to '0' */
                    $curval = '0';
                } elseif (!isset($intf->$prop)) {
                    $curval = ($this->interface->$key->$prop instanceof BooleanField) ? '0' : '';
                } else {
                    $curval = $intf->$prop;
                }

                if ($curval != $value) {
                    $changed = true;
                    break;
                }
            }

            /* flush actions that need to be applied */
            if ($changed) {
                $this->store_if_todo($key, [
                    'pending_action' => $intf->if != $interfaces[$key]['if'] ? 'relink' : 'update',
                    'pending' => $this->interface->$key->toLegacy(),
                ]);
            }

            $existing_ifnames[] = $key;
        }

        foreach ($interfaces as $key => $intf) {
            if (!isset(Config::getInstance()->object()->interfaces->$key)) {
                $newIdentifier = $intf['identifier'];
                if (empty($newIdentifier)) {
                    $next_if = 1;
                    do {
                        if ($next_if > 99999) {
                            throw new UserException(gettext('Interface cant be added, as the max amount of interfaces has been reached.'));
                        }
                        $newIdentifier = 'opt' . $next_if;
                        $next_if++;
                    } while (in_array($newIdentifier, $existing_ifnames));
                } elseif (!preg_match('/^opt[1-9][0-9]{0,4}$/', $newIdentifier)) {
                    throw new UserException(sprintf(gettext('Specified interface identifier "%s" is invalid.'), $newIdentifier));
                } elseif (in_array($newIdentifier, $existing_ifnames)) {
                    throw new UserException(sprintf(gettext('Specified interface identifier "%s" is not unique.'), $newIdentifier));
                }
                $existing_ifnames[] = $newIdentifier;

                /* register anchor with description, the rest of the data is stored in pending */
                $newif = Config::getInstance()->object()->interfaces->addChild($newIdentifier);
                $newif->if = $intf['if'];
                $newif->descr = $intf['descr'];

                $node = $this->interface->$key;
                if ($node !== null) {
                    $this->store_if_todo($newIdentifier, [
                        'pending' => $node->toLegacy(),
                        'pending_action' => 'update',
                    ]);

                    /* We want the node to return the new network identifier as the uuid not
                    the internal random generated uuid by the ArrayField.
                    Assignments use identifier as the uuid in the config.xml */
                    $node->setAttributeValue('uuid', $newIdentifier);
                }
            }
        }
        return true;
    }

    public function performValidation($validateFullModel = false)
    {
        $messages = parent::performValidation($validateFullModel);
        $gateways = new Gateways();
        $mediaopts = json_decode((new Backend())->configdRun('interface list media-opts'), true) ?? [];
        foreach ($this->interface->iterateItems() as $ifname => $if) {
            if (!$validateFullModel && !$if->isFieldChanged()) {
                continue;
            }
            $key = $if->__reference;
            if (preg_match('/^bridge[0-9]/', $if->if->getValue())) {
                foreach (Config::getInstance()->object()->xpath('/*/bridges/bridged') as $node) {
                    if (in_array($ifname, explode(',', $node->members))) {
                        $msg = sprintf(
                            gettext('You cannot set device %s to interface %s because it cannot be a member of itself.'),
                            $if->if,
                            $ifname
                        );
                        $messages->appendMessage(new Message($msg, $key . ".if"));
                    }
                }
            }
            if ($if->type4->isEqual('staticv4')) {
                if ($if->ipaddr->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('An address is required when configuring static mode'),
                        $key . ".ipaddr"
                    ));
                }
                if (!$if->gateway->isEmpty() && $gateways->getInterfaceName($if->gateway->getValue()) != $ifname) {
                    $messages->appendMessage(new Message(
                        gettext('This gateway belongs to a different interface.'),
                        $key . ".gateway"
                    ));
                }
            }
            if (!empty($if->pppType()) && !in_array($if->type4->getValue(), ['', $if->pppType()])) {
                $messages->appendMessage(new Message(
                    sprintf(gettext('This device only supports "%s" as its type.'), $if->pppType()),
                    $key . ".type4"
                ));
            } elseif (empty($if->pppType()) && in_array($if->type4->getValue(), ['ppp', 'pppoe', 'l2tp'])) {
                $messages->appendMessage(new Message(
                    gettext('A point-to-point type only works with a matching device.'),
                    $key . ".type4"
                ));
            }
            if ($if->pppType() != 'pppoe' && $if->type6->isEqual('pppoev6')) {
                $messages->appendMessage(new Message(
                    gettext('PPPoEv6 only works with a PPPoE device.'),
                    $key . ".type6"
                ));
            }

            if ($if->type6->isEqual('dhcp6') && $if->{'dhcp6-ia-pd-len'}->isNumeric()) {
                $pdlen = $if->{'dhcp6-ia-pd-len'}->getValue();
                $ipv6_num_prefix_ids = $pdlen < 0 ? 0 : pow(2, $pdlen);
                $dhcp6_prefix_id = intval($if->{'dhcp6-prefix-id'}->getValue(), 16);
                if ($dhcp6_prefix_id < 0 || $dhcp6_prefix_id >= $ipv6_num_prefix_ids) {
                    $messages->appendMessage(new Message(
                        gettext('You specified an IPv6 prefix ID that is out of range.'),
                        $key . ".dhcp6-prefix-id"
                    ));
                }
            } elseif ($if->type6->isEqual('idassoc6') || $if->type6->isEqual('track6')) {
                if ($if->{'track6-interface'}->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('A parent interface is required for this type.'),
                        $key . ".track6-interface"
                    ));
                }
            } elseif ($if->type6->isEqual('staticv6')) {
                if ($if->ipaddrv6->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('An address is required when configuring static mode'),
                        $key . ".ipaddrv6"
                    ));
                }
                if (!$if->gatewayv6->isEmpty() && $gateways->getInterfaceName($if->gatewayv6->getValue()) != $ifname) {
                    $messages->appendMessage(new Message(
                        gettext('This gateway belongs to a different interface.'),
                        $key . ".gatewayv6"
                    ));
                }
            }

            if (
                !$if->media->isEmpty() && (
                !isset($mediaopts[$if->media->getValue()]) ||
                !in_array($if->if->getValue(), $mediaopts[$if->media->getValue()]['ifs'])
                )
            ) {
                $tmp = [];
                foreach ($mediaopts as $val => $opt) {
                    if (in_array($if->if->getValue(), $opt['ifs'])) {
                        $tmp[] = $val;
                    }
                }
                $messages->appendMessage(new Message(
                    sprintf(
                        gettext('Selected media type not valid for this interface (available: %s).'),
                        implode(",", $tmp)
                    ),
                    $key . ".media"
                ));
            }

            if (!$if->spoofmac->isEmpty() && !$if->if->canSpoofmac()) {
                $messages->appendMessage(new Message(
                    gettext('Cannot assign a MAC address to this type of interface.'),
                    $key . ".spoofmac"
                ));
            }

            if (!$if->if->isConfigurable()) {
                if (!$if->type4->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('Cannot assign an IP configuration type to a tunnel interface.'),
                        $key . ".type4"
                    ));
                }
                if (!$if->type6->isEmpty()) {
                    $messages->appendMessage(new Message(
                        gettext('Cannot assign an IP configuration type to a tunnel interface.'),
                        $key . ".type6"
                    ));
                }
            }
        }

        return $messages;
    }
}
