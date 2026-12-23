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

namespace tests\OPNsense\Interfaces;

use OPNsense\Core\AppConfig;
use OPNsense\Core\Config;
use OPNsense\Auth\User;


class UserTest extends \PHPUnit\Framework\TestCase
{
    protected function setUp(): void
    {
        (new AppConfig())->update('application.configDir', __DIR__ . '/config/');
        Config::getInstance()->forceReload();
    }

    /**
     * Scope should be locked
     */
    public function testScopeNewEntryChange()
    {
        $usermdl = new User();
        $this_user = $usermdl->user->Add();
        $this_user->name = 'XXXXXX1';
        $this_user->scrambled_password = '1'; /* a new user requires a password */
        $this_user->scope = 'user';
        $this->assertEmpty($usermdl->validate(), 'default set again');

        $this_user = $usermdl->user->Add();
        $this_user->name = 'XXXXXX2';
        $this_user->scrambled_password = '1'; /* a new user requires a password */
        $this_user->scope = 'automation';
        $this->assertEmpty($usermdl->validate(), 'non default set');
    }

    /**
     * Scope should be locked
     */
    public function testScopeExistingEntryChange()
    {
        $usermdl = new User();
        $this_user = $usermdl->getUserByName('root');
        $this_user->scope = 'user';
        $this->assertNotEmpty($usermdl->validate(), 'root user changed scope');
    }
}
