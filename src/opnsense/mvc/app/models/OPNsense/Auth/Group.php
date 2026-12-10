<?php

/*
 * Copyright (C) 2024 Deciso B.V.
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

namespace OPNsense\Auth;

use OPNsense\Base\BaseModel;
use OPNsense\Base\Messages\Message;

/**
 * Class Group
 * @package OPNsense\System
 */
class Group extends BaseModel
{
    /**
     * {@inheritdoc}
     */
    public function performValidation($validateFullModel = false)
    {
        $messages = parent::performValidation($validateFullModel);

        $system_group_exists = static function (string $name): ?bool {
            static $system_groups = null;
            if ($system_groups === null) {
                $groups = [];
                try {
                    $group_file = new \SplFileObject('/etc/group', 'r');
                    $group_file->setFlags(
                        \SplFileObject::DROP_NEW_LINE | \SplFileObject::SKIP_EMPTY | \SplFileObject::READ_AHEAD
                    );
                    foreach ($group_file as $record) {
                        if (str_starts_with(ltrim($record), '#')) {
                            continue;  // skip comments
                        }
                        $fields = explode(':', $record);
                        if (count($fields) >= 3) {
                            $groups[$fields[0]] = true;
                        }
                    }
                } catch (\RuntimeException $exception) {
                    error_log('Unable to read system groups (/etc/group).');
                    return null;
                }
                $system_groups = $groups;
            }
            return isset($system_groups[$name]);
        };

        foreach ($this->group->iterateItems() as $node) {
            if (!$validateFullModel && !$node->isFieldChanged()) {
                continue;
            }
            $key = $node->__reference;
            if ($node->name->isFieldChanged()) {
                $exists = $system_group_exists((string)$node->name);
                if ($exists === null) {
                    $messages->appendMessage(
                        new Message(gettext('Unable to read system groups. Assume all groups are reserved.'), $key . '.name')
                    );
                } elseif ($exists) {
                    $messages->appendMessage(
                        new Message(gettext('This group name is reserved for system use.'), $key . '.name')
                    );
                }
            }
        }
        return $messages;
    }
}
