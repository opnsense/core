<?php

/**
 *    Copyright (C) 2020 Deciso B.V.
 *
 *    All rights reserved.
 *
 *    Redistribution and use in source and binary forms, with or without
 *    modification, are permitted provided that the following conditions are met:
 *
 *    1. Redistributions of source code must retain the above copyright notice,
 *       this list of conditions and the following disclaimer.
 *
 *    2. Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *
 *    THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 *    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 *    AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *    AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 *    OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 *    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 *    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 *    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *    POSSIBILITY OF SUCH DAMAGE.
 *
 */

namespace OPNsense\IDS\FieldTypes;

use OPNsense\Base\FieldTypes\BaseListField;
use OPNsense\Core\Backend;

/**
 * Class PolicyContentField
 * @package OPNsense\IDS\FieldTypes
 */
class PolicyContentField extends BaseListField
{
    /**
     * @var array|null cached rule metadata options
     */
    private static $internalStaticOptionList = null;

    /**
     * Load metadata only when a caller needs policy options.
     */
    private function loadOptions()
    {
        if (self::$internalStaticOptionList === null) {
            $response = (new Backend())->configdRun('ids list rulemetadata');
            $data = json_decode($response, true);
            if (!is_array($data)) {
                return;
            }
            self::$internalStaticOptionList = [];
            foreach ($data as $prop => $values) {
                foreach ($values as $value) {
                    self::$internalStaticOptionList["{$prop}.{$value}"] = $value;
                }
            }
        }
        $this->internalOptionList = self::$internalStaticOptionList;
    }

    protected function getNodeOptions()
    {
        $this->loadOptions();
        return parent::getNodeOptions();
    }

    public function getValidators()
    {
        if ($this->isSet()) {
            $this->loadOptions();
        }
        return parent::getValidators();
    }
}
