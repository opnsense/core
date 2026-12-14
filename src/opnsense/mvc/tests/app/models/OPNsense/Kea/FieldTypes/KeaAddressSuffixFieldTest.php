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

namespace tests\OPNsense\Kea\FieldTypes;

use OPNsense\Base\Validation;
use OPNsense\Kea\FieldTypes\KeaAddressSuffixField;

class KeaAddressSuffixFieldTest extends \PHPUnit\Framework\TestCase
{
    public function testCanonicalValues()
    {
        $field = new KeaAddressSuffixField();
        foreach (['::0001' => '::1', '::ABCD:0001' => '::abcd:1', '::0:0:0:0' => '::0'] as $input => $expected) {
            $field->setValue($input);
            $this->assertSame($expected, $field->getValue());
        }
        // Do not turn an invalid five-hextet suffix into a valid four-hextet suffix.
        $field->setValue('::0:1:2:3:4');
        $this->assertSame('::0:1:2:3:4', $field->getValue());
    }

    public function testSuffixValidation()
    {
        $field = new KeaAddressSuffixField();
        $valid = ['::1', '::0001', '::0', '::a:b:c', '::1234:5678:9abc:def0', '::FFFF:FFFF:FFFF:FFFF'];
        $invalid = [
            '::', '::1:2:3:4:5', '::0:1:2:3:4', '0:0:0:0::1', '2001:db8::1',
            '::12345', '::1/64', '::1/128', '::ffff:192.0.2.1', '::1%em0',
            '::1,::2', '192.0.2.1', 'any',
        ];
        foreach (array_merge($valid, $invalid) as $address) {
            $field->setValue($address);
            $validation = new Validation();
            foreach ($field->getValidators() as $validator) {
                $validation->add('address', $validator);
            }
            $messages = $validation->validate(['address' => $field->getValue()]);
            $this->assertSame(in_array($address, $valid) ? 0 : 1, count($messages), $address);
        }
    }
}
