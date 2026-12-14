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

namespace OPNsense\Kea\FieldTypes;

use OPNsense\Base\FieldTypes\NetworkField;

/**
 * A host suffix for the first /64 of a dynamic subnet, never a complete static address.
 */
class KeaAddressSuffixField extends NetworkField
{
    protected $internalAddressFamily = 'ipv6';
    protected $internalNetMaskAllowed = false;
    protected $internalWildcardEnabled = false;

    public function setValue($value)
    {
        parent::setValue($value);
        if (!$this->isEmpty() && $this->isValidInput($this->internalValue)) {
            // UniqueConstraint compares strings, so equivalent suffixes must have the same spelling.
            $canonical = inet_ntop(inet_pton($this->internalValue));
            // Keep an explicit host hextet for the zero suffix, as required by the suffix notation.
            parent::setValue($canonical === '::' ? '::0' : $canonical);
        }
    }

    protected function isValidInput($input)
    {
        // At most four explicit hextets after :: keeps every host bit within the lower 64 bits.
        return parent::isValidInput($input) &&
            preg_match('/^::(?:[0-9a-f]{1,4}:){0,3}[0-9a-f]{1,4}$/D', $input) === 1;
    }

    protected function defaultValidationMessage()
    {
        return gettext('Specify an IPv6 suffix within ::/64 (e.g., ::1).');
    }
}
