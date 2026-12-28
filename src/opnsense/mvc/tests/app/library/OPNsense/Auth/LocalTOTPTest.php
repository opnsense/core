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
 *  THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 *  INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 *  AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 *  OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 *  SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 *  CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 *  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 */

namespace tests\OPNsense\Auth;

use OPNsense\Auth\LocalTOTP;
use OPNsense\Core\AppConfig;

class LocalTOTPTest extends \PHPUnit\Framework\TestCase
{
    public function testTokenIsConsumedOnlyAfterSuccessfulLogin(): void
    {
        $user = (object)[
            'name' => 'alice',
            'disabled' => '',
            'password' => password_hash('correct', PASSWORD_BCRYPT, ['cost' => 4]),
            'otp_seed' => 'JBSWY3DPEHPK3PXP',
        ];
        $auth = $this->getMockBuilder(LocalTOTP::class)->onlyMethods(['getUser'])->getMock();
        $auth->method('getUser')->with($user->name)->willReturn($user);

        $app = new AppConfig();
        $original = $app->application->configDir;
        $dir = sys_get_temp_dir() . '/totp-' . bin2hex(random_bytes(8));
        $this->assertTrue(mkdir($dir, 0700));
        try {
            $app->update('application.configDir', $dir);
            $token = $auth->testToken($user->otp_seed);
            $this->assertFalse($auth->authenticate($user->name, $token . 'wrong'));
            $this->assertTrue($auth->authenticate($user->name, $token . 'correct'));
            $this->assertFalse($auth->authenticate($user->name, $token . 'correct'));
        } finally {
            $app->update('application.configDir', $original);
            if (is_file($dir . '/totp.db')) {
                unlink($dir . '/totp.db');
            }
            rmdir($dir);
        }
    }
}
