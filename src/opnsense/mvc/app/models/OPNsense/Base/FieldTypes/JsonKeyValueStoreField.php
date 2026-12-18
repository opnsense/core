<?php

/*
 * Copyright (C) 2015-2025 Deciso B.V.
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

namespace OPNsense\Base\FieldTypes;

use OPNsense\Core\Backend;

/**
 * Class JsonKeyValueStoreField, use a json encoded file as selection list
 * @package OPNsense\Base\FieldTypes
 */
class JsonKeyValueStoreField extends BaseListField
{
    /**
     * @var bool automatically select all when none is selected
     */
    private $internalSelectAll = false;

    /**
     * @var string action to send to configd to populate the provided source
     */
    private $internalConfigdPopulateAct = "";

    /**
     * @var bool sort by value (default is by key)
     */
     private $internalSortByValue = false;

    /**
     * @var array cache configd responses for the lifetime of this object
     */
    protected static $internalStaticContent = [];

    /**
     * @var Backend|null initialize with null, set Backend later in getBackend()
     */
    private $backend = null;

    /**
     * @param string $value automatically select all when none is selected
     */
    public function setSelectAll($value)
    {
        if (strtoupper(trim($value)) == 'Y') {
            $this->internalSelectAll = true;
        } else {
            $this->internalSelectAll = false;
        }
    }

    /**
     * @param string $value configd action to run
     */
    public function setConfigdPopulateAct($value)
    {
        $this->internalConfigdPopulateAct = $value;
    }

    /**
     * populate selection data
     */
    protected function actionPostLoadingEvent()
    {
        $data = null;
        $cachename = $this->internalConfigdPopulateAct;

        if (!empty($this->internalConfigdPopulateAct)) {
            if (isset(static::$internalStaticContent[$cachename])) {
                /* cached for the lifetime of this session */
                $data = static::$internalStaticContent[$cachename];
            } else {
                /* initial configd call  */
                $data = json_decode(
                    ($this->getBackend())->configdRun($this->internalConfigdPopulateAct, false, 20),
                    true
                );
            }
        }

        if ($data != null) {
            static::$internalStaticContent[$cachename] = $data;

            // Support optgroups
            $this->internalOptionList = [];
            foreach ($data as $key => $value) {
                if (!is_array($value)) {
                    // flat form: { "id": "Label" }
                    $this->internalOptionList[$key] = $value;
                } else {
                    // grouped form: { "Group": { "id": "Label", ... } }
                    foreach ($value as $subkey => $subval) {
                        $this->internalOptionList[$subkey] = [
                            'optgroup' => gettext($key),
                            'value' => $subval,
                        ];
                    }
                }
            }

            if ($this->internalSelectAll && $this->internalValue == "") {
                $this->internalValue = implode(',', array_keys($this->internalOptionList));
            }
        }
    }

    /**
     * change default sorting order (value vs key)
     * @param $value boolean value Y/N
     */
    public function setSortByValue($value)
    {
        if (trim(strtoupper($value)) == "Y") {
            $this->internalSortByValue = true;
        } else {
            $this->internalSortByValue = false;
        }
    }

    /**
     * get valid options, descriptions and selected value
     * @return array
     */
    public function getNodeData()
    {
        // set sorting by key (default) or value
        if ($this->internalSortByValue) {
            natcasesort($this->internalOptionList);
        } else {
            ksort($this->internalOptionList);
        }
        return parent::getNodeData();
    }

    /**
     * Set the backend used to populate this field, only used for unit-testing!
     */
    public function hookBackend(Backend $value)
    {
        $this->backend = $value;
    }

    /**
     * Get the backend so it doesn't stay as null
     */
    private function getBackend()
    {
        if ($this->backend === null) {
            $this->backend = new Backend();
        }

        return $this->backend;
    }
}
