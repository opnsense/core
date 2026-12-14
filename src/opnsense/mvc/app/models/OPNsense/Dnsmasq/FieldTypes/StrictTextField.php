<?php

/*
 * Copyright (C) 2026 Greelan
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

namespace OPNsense\Dnsmasq\FieldTypes;

use OPNsense\Base\FieldTypes\TextField;
use OPNsense\Base\Validators\CallbackValidator;

/**
 * Text written to the Dnsmasq configuration file, which Dnsmasq refuses to load when a quote is not closed.
 */
class StrictTextField extends TextField
{
    /**
     * @var bool allow spaces and tabs
     */
    protected $internalAllowSpaces = false;

    /**
     * @var bool allow newlines, Dnsmasq reads one option per line and a newline would start a new one
     */
    protected $internalAllowNewlines = false;

    /**
     * @var bool allow special control characters
     */
    protected $internalAllowSpecial = false;

    /**
     * @var bool allow quotes that are not closed
     */
    protected $internalAllowUnclosedQuotes = false;

    /**
     * @param string $value Y/N
     */
    public function setAllowUnclosedQuotes($value): void
    {
        $this->internalAllowUnclosedQuotes = strtoupper(trim($value)) === 'Y';
    }

    /**
     * Dnsmasq only reads a backslash as an escape inside quotes, and never reads the character after a
     * closing quote as a quote:
     * https://github.com/imp/dnsmasq/blob/cf08eeee12b0f76a1259736c7795bfae82e08d2c/src/option.c#L5494-L5528
     *
     * @return array list of validators for this field
     */
    public function getValidators()
    {
        $validators = parent::getValidators();

        if (!$this->internalAllowUnclosedQuotes) {
            $validators[] = new CallbackValidator(["callback" => function ($value) {
                /* remove each quoted string and the character after it, a quote left over is not closed */
                if (str_contains(preg_replace('/"(?:\\\\.|[^"\\\\])*".?/s', '', (string)$value), '"')) {
                    return [gettext('Quotes (") must be closed.')];
                }
                return [];
            }]);
        }

        return $validators;
    }
}
