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

namespace tests\OPNsense\Base\FieldTypes;

use OPNsense\Base\FieldTypes\JsonKeyValueStoreField;
use OPNsense\Core\Backend;

/**
 * Class JsonKeyValueStoreField, use a json encoded file as selection list
 * @package OPNsense\Base\FieldTypes
 */
class JsonKeyValueStoreFieldTest extends Field_Framework_TestCase
{
    public function testActionPostLoadingEvent()
    {   
        $action = 'testConfigdRun';

        // Mock backend to see if configd is called correctly and give back a set value
        $backend = $this->createMock(Backend::class);
        $backend->expects($this->once())
            ->method('configdRun')
            ->with($action, false, 20)
            ->willReturn('{"input":"output"}');

        // Run test twice but expect backend call once to test caching
        $fields = [];
        foreach ([1, 2] as $_) {
            $field = new JsonKeyValueStoreField();
            $field->setRequired('Y');
            $field->setConfigdPopulateAct($action);
            $field->hookBackend($backend);
            $field->eventPostLoading();
            $fields[] = $field;
            $field->setValue('input');
            $this->assertEmpty($this->validate($field));
        }

        $expectedOutput = ['input' => ['value' => 'output','selected' => 1,]];
        $this->assertSame($expectedOutput, $fields[0]->getNodeData());
        $this->assertSame($expectedOutput, $fields[1]->getNodeData());
    }
}