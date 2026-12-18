<?php

/*
 * Copyright (C) 2025 Deciso B.V.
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

namespace OPNsense\Hostdiscovery\Api;

use OPNsense\Base\ApiMutableServiceControllerBase;
use OPNsense\Core\Backend;
use OPNsense\Core\Config;

class ServiceController extends ApiMutableServiceControllerBase
{
    protected static $internalServiceClass = '\OPNsense\Hostdiscovery\Hostwatch';
    protected static $internalServiceTemplate = 'OPNsense/Hostdiscovery';
    protected static $internalServiceEnabled = 'general.enabled';
    protected static $internalServiceName = 'hostwatch';

    private function getHosts()
    {
        $if_descr = [];

        foreach ((Config::getInstance()->object())->interfaces->children() as $key => $node) {
            if (!empty((string)$node->if)) {
                $descr = (string)$node->descr;
                $if_descr[(string)$node->if] = strlen($descr) ? $descr : strtoupper($key);
            }
        }

        $data = json_decode((new Backend())->configdRun('hostwatch dump_full'), true) ?? [];
        $records = [];
        foreach ((!empty($data) && !empty($data['rows'])) ? $data['rows'] : [] as $rec) {
            $records[] = [
                'source' => $data['source'],
                'interface_name' => $if_descr[$rec[0]] ?? $rec[0],
                'ether_address' => $rec[1],
                'ip_address' => $rec[2],
                'organization_name' => $rec[3],
                'first_seen' => $rec[4],
                'last_seen' => $rec[5]
            ];
        }

        return $records;
    }

    public function searchAction()
    {
        return $this->searchRecordsetBase($this->getHosts());
    }

    public function downloadHostsAction()
    {
        $this->exportCsv($this->getHosts());
    }
}
