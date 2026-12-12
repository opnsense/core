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

namespace OPNsense\Trust\FieldTypes;

use OPNsense\Base\FieldTypes\BaseListField;
use OPNsense\Core\Backend;

class TLSGroupField extends BaseListField
{
    // RFC 10024 hybrid TLS groups and the standalone ML-KEM groups in OpenSSL.
    private const HYBRID_GROUPS = ['x25519mlkem768', 'secp256r1mlkem768', 'secp384r1mlkem1024'];
    private const POST_QUANTUM_GROUPS = ['mlkem512', 'mlkem768', 'mlkem1024'];

    private static ?array $groupVersions = null;

    private function getGroupVersions(): array
    {
        return self::$groupVersions ??= json_decode(
            (new Backend())->configdRun('system tls groups-versions'),
            true
        ) ?? [];
    }

    protected function actionPostLoadingEvent()
    {
        $groups = array_keys($this->getGroupVersions());
        $this->internalOptionList = array_combine($groups, $groups);
    }

    public static function formatGroupList(array $groups): string
    {
        $hybridGroups = [];
        $postQuantumGroups = [];
        $otherGroups = [];
        foreach ($groups as $group) {
            $name = strtolower($group);
            if (in_array($name, self::HYBRID_GROUPS, true)) {
                $hybridGroups[] = $group;
            } elseif (in_array($name, self::POST_QUANTUM_GROUPS, true)) {
                $postQuantumGroups[] = $group;
            } else {
                $otherGroups[] = $group;
            }
        }

        // Separate tiers allow the server to request a preferred key share before falling back.
        $tiers = array_filter([$hybridGroups, $postQuantumGroups, $otherGroups]);
        return implode('/', array_map(static fn (array $tier) => implode(':', $tier), $tiers));
    }

    public function requiresTLS13(): bool
    {
        $groups = $this->getValues();
        $tls13Groups = array_keys($this->getGroupVersions(), 'TLSv1.3', true);
        return !empty($groups) && !array_diff($groups, $tls13Groups);
    }
}
