#!/usr/local/bin/php
<?php

/*
 * Copyright (C) 2014-2025 Deciso B.V.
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
require_once("auth.inc");
require_once("config.inc");
require_once("util.inc");

$authfactory = (new OPNsense\Auth\AuthenticationFactory());

// query all configured auth servers, exit when no relevant ldap servers are setup
$all_authservers = [];
foreach ($authfactory->listServers() as $server) {
    if (in_array($server['type'], ['ldap-totp', 'ldap']) && !empty($server['ldap_sync_create_local_users'])) {
        $all_authservers[] = $server;
    }
}

if (!empty($all_authservers)) {
    if (
        class_exists(\OPNsense\Auth\SSOProviders\OIDC::class) &&
        iterator_count((new \OPNsense\Auth\SSOProviders\OIDC())->listProviders()) > 0
    ) {
        // XXX: LDAP and OIDC users share scope 'automation' without a provider marker.
        openlog("audit", LOG_ODELAY, LOG_AUTH);
        syslog(LOG_NOTICE, "Skipping LDAP user cleanup because OIDC is also configured, to avoid deleting OIDC users.");
        exit(0);
    }

    // gather all automatically imported users
    $userdb = [];
    foreach (OPNsense\Core\Config::getInstance()->object()->system->children() as $key => $value) {
        if ($key == 'user' && !empty($value->name) && !empty($value->scope) && $value->scope == 'automation') {
            $userdb[(string)$value->name] = [];
        }
    }

    // query relevant auth servers
    $defunct_servers = [];
    foreach ($all_authservers as $server) {
        if (strstr($server['ldap_urltype'], "Standard") || strstr($server['ldap_urltype'], "StartTLS")) {
            $ldap_uri = "ldap://";
        } else {
            $ldap_uri = "ldaps://";
        }
        $ldap_uri .= is_ipaddrv6($server['host']) ? "[{$server['host']}]" : $server['host'];
        if (!empty($server['ldap_port'])) {
            $ldap_uri .= ":{$server['ldap_port']}";
        }

        $authserver = $authfactory->get($server['name']);
        $authserver->connect($ldap_uri, $server['ldap_binddn'], $server['ldap_bindpw']);
        $result = $authserver->searchUsers('*', $server['ldap_attr_user'], $server['ldap_extended_query']);
        if ($result === false) {
            $defunct_servers[] = $server['name'];
        } else {
            $matchcase = empty($server['caseInSensitiveUsernames']);
            foreach ($result as $remoteuser) {
                foreach ($userdb as $localuser => $data) {
                    if ($matchcase && $localuser == $remoteuser['name']) {
                        $userdb[$localuser][] = $server['name'];
                    } elseif (!$matchcase && strtolower($localuser) == strtolower($remoteuser['name'])) {
                        $userdb[$localuser][] = $server['name'];
                    }
                }
            }
        }
    }

    // cleanup or report
    OPNsense\Core\Config::getInstance()->lock();
    $config = OPNsense\Core\Config::getInstance()->toArray(listtags());
    $a_user = &config_read_array('system', 'user');
    openlog("audit", LOG_ODELAY, LOG_AUTH);
    $defunct_servers = implode(",", $defunct_servers);
    $removed = [];
    foreach ($userdb as $localuser => $data) {
        if (empty($userdb[$localuser])) {
            // user not found
            if (!empty($defunct_servers)) {
                syslog(LOG_NOTICE, sprintf(
                    "keeping automatically created user \"%s\" since we are unable to contact all configured servers [%s]",
                    $localuser,
                    $defunct_servers
                ));
            } else {
                syslog(LOG_NOTICE, sprintf(
                    "remove automatically created user \"%s\" since none of the remote servers seems to know it anymore",
                    $localuser
                ));
                foreach ($a_user as $idx => $user) {
                    if ($user['name'] == $localuser) {
                        if (!empty($localuser['shell'])) {
                            mwexecf(exec_safe('/usr/sbin/pw userdel -n %s', [$localuser]));
                        }
                        unset($a_user[$idx]);
                        $removed[] = $localuser;
                        break;
                    }
                }
            }
        }
    }
    if (!empty($removed)) {
        write_config(sprintf('The users "%s" where successfully removed.', implode(",", $removed)));
    }
}
