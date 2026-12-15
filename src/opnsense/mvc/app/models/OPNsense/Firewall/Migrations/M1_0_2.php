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

namespace OPNsense\Firewall\Migrations;

use OPNsense\Base\BaseModelMigration;
use OPNsense\Firewall\Alias;

/**
 * URL and URL Table aliases share the same parser. Alias.uniqueid() excludes the alias type,
 * so changing only the type leaves the cache key and cached contents untouched:
 * https://github.com/opnsense/core/blob/218c59f0984fc8adeffa9ed6ba746ea4c5360700/src/opnsense/scripts/filter/lib/alias/__init__.py#L120
 * Clear refresh overrides to preserve one-shot behavior.
 */
class M1_0_2 extends BaseModelMigration
{
    public function run($model)
    {
        if (!($model instanceof Alias)) {
            return;
        }

        foreach ($model->aliases->alias->iterateItems() as $alias) {
            if ($alias->type->isEqual('url')) {
                $alias->type->setValue('urltable');
                // updatefreq was accidentally allowed before https://github.com/opnsense/core/commit/0abf31490f86774fb60f892a655e3a68bc090013
                $alias->updatefreq->setValue('');
                // do not let unrelated legacy validation block migration
                $alias->type->markUnchanged();
                $alias->updatefreq->markUnchanged();
            }
        }
    }
}
