<?php

/*
 * Copyright (C) 2026 Konstantinos Spartalis <cspartalis@potatonetworks.com>
 * Copyright (C) 2023 Deciso B.V.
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

namespace OPNsense\Core\Api;

use OPNsense\Base\ApiControllerBase;
use OPNsense\Core\AppConfig;
use OPNsense\Core\Backend;
use OPNsense\Core\Config;
use OPNsense\Core\File;
use OPNsense\Core\Shell;
use OPNsense\Backup\Local;

/**
 * Class BackupController
 * @package OPNsense\Core\Api
 */
class BackupController extends ApiControllerBase
{
    /**
     * return available providers and their backup locations
     * @return array
     */
    private function providers()
    {
        $result = [];
        $result['this'] = ['description' => gettext('This Firewall'), 'dirname' => '/conf/backup'];
        if (class_exists('\Deciso\OPNcentral\Central')) {
            $central = new \Deciso\OPNcentral\Central();
            $central->setUserScope($this->getUserName());
            $ctrHosts = [];
            foreach ($central->hosts->host->getNodes() as $itemid => $item) {
                $ctrHosts[$itemid] = ['description' => $item['description']];
            }
            foreach (glob('/conf/remote.backups/*') as $filename) {
                $dirname = basename($filename);
                if (isset($ctrHosts[$dirname])) {
                    $result[$dirname] = $ctrHosts[$dirname];
                    $result[$dirname]['dirname'] = $filename;
                }
            }
        }
        return $result;
    }

    /**
     * list available providers
     * @return array
     */
    public function providersAction()
    {
        return ['items' => $this->providers()];
    }

    /**
     * list available backups for selected host
     */
    public function backupsAction($host)
    {
        $result = ['items' => []];
        $providers = $this->providers();
        if (!empty($providers[$host])) {
            foreach (glob($providers[$host]['dirname'] . "/config-*.xml") as $filename) {
                $xmlNode = @simplexml_load_file($filename, "SimpleXMLElement", LIBXML_NOERROR | LIBXML_ERR_NONE);
                if (isset($xmlNode->revision)) {
                    $cfg_item = [
                        'time' => (string)$xmlNode->revision->time,
                        'time_iso' => date('c', (int)$xmlNode->revision->time),
                        'description' => (string)$xmlNode->revision->description,
                        'username' => (string)$xmlNode->revision->username,
                        'filesize' => filesize($filename),
                        'id' => basename($filename)
                    ];
                    $result['items'][] = $cfg_item;
                }
            }
            // sort newest first
            usort($result['items'], function ($item1, $item2) {
                return ($item1['time'] < $item2['time']) ? 1 : -1;
            });
        }
        return $result;
    }

    /**
     * diff two backups for selected host
     */
    public function diffAction($host, $backup1, $backup2)
    {
        $result = ['items' => []];
        $providers = $this->providers();
        if (!empty($providers[$host])) {
            $bckfilename1 = null;
            $bckfilename2 = null;
            foreach (glob($providers[$host]['dirname'] . "/config-*.xml") as $filename) {
                $bckfilename = basename($filename);
                if ($backup1 == $bckfilename) {
                    $bckfilename1 = $filename;
                } elseif ($backup2 == $bckfilename) {
                    $bckfilename2 = $filename;
                }
            }
            if (!empty($bckfilename1) && !empty($bckfilename2)) {
                $diff = Shell::shell_safe('/usr/bin/diff -u %s %s', [$bckfilename2, $bckfilename1], true);
                if (!empty($diff)) {
                    foreach ($diff as $line) {
                        $result['items'][] = htmlspecialchars($line, ENT_QUOTES | ENT_HTML401);
                    }
                }
            }
        }
        return $result;
    }

    /**
     * delete local backup
     */
    public function deleteBackupAction($backup)
    {
        $this->throwReadOnly();
        if (!$this->request->isPost()) {
            return ['status' => 'failed'];
        }
        foreach (glob("/conf/backup/config-*.xml") as $filename) {
            $bckfilename = basename($filename);
            if ($backup === $bckfilename) {
                @unlink($filename);
                return ['status' => 'deleted'];
            }
        }
        return ['status' => 'not_found'];
    }

    /**
     * revert to local backup from history
     */
    public function revertBackupAction($backup)
    {
        $this->throwReadOnly();
        if (!$this->request->isPost()) {
            return ['status' => 'failed'];
        }
        foreach (glob("/conf/backup/config-*.xml") as $filename) {
            $bckfilename = basename($filename);
            if ($backup === $bckfilename) {
                $cnf = Config::getInstance();
                $cnf->restoreBackup($filename);
                $cnf->save();
                return ['status' => 'reverted'];
            }
        }
        return ['status' => 'not_found'];
    }

    /**
     * download specified backup, when left empty the latest is offered
     */
    public function downloadAction($host, $backup = null)
    {
        $providers = $this->providers();
        if (!empty($providers[$host])) {
            foreach (array_reverse(glob($providers[$host]['dirname'] . "/config-*.xml")) as $filename) {
                if (empty($backup) || $backup == basename($filename)) {
                    $payload = @simplexml_load_file($filename);
                    $hostname = '';
                    if ($payload !== false && isset($payload->system) && isset($payload->system->hostname)) {
                        $hostname = $payload->system->hostname . "." . $payload->system->domain;
                    }
                    $target_filename = urlencode('config-' . $hostname . '-' . explode('/config-', $filename, 2)[1]);
                    $this->response->setContentType('application/octet-stream');
                    $this->response->setRawHeader("Content-Disposition: attachment; filename=" . $target_filename);
                    $this->response->setRawHeader("Content-length: " . filesize($filename));
                    $this->response->setRawHeader("Pragma: no-cache");
                    $this->response->setRawHeader("Expires: 0");
                    $this->response->setContent(fopen($filename, 're'), true);
                    break;
                }
            }
        }
    }

    public function getSettingsAction()
    {
        return ['backup' => (new \OPNsense\Core\Backup())->getNodes()];
    }

    public function setSettingsAction()
    {
        $this->throwReadOnly();
        if (!$this->request->isPost()) {
            $this->response->setStatusCode(405);
            return ['status' => 'failed'];
        }

        $post = $this->request->getPost('backup');
        if (!is_array($post)) {
            return ['status' => 'failed'];
        }

        Config::getInstance()->lock();
        $mdlBackup = new \OPNsense\Core\Backup();
        $mdlBackup->setNodes($post);

        $valMsgs = $mdlBackup->performValidation();
        if (count($valMsgs) > 0) {
            $validations = [];
            foreach ($valMsgs as $msg) {
                $validations['backup.' . $msg->getField()] = $msg->getMessage();
            }
            return ['status' => 'failed', 'validations' => $validations];
        }

        $mdlBackup->serializeToConfig();
        Config::getInstance()->save('Changed backup settings');

        if (isset($post['pushtime'])) {
            $backend = new Backend();
            $backend->configdRun('template reload OPNsense/Cron');
            $backend->configdRun('cron restart');
        }

        return ['status' => 'success'];
    }

    public function downloadConfigAction()
    {
        if (!$this->request->isPost()) {
            $this->response->setStatusCode(405);
            return ['status' => 'failed', 'message' => gettext('Invalid request.')];
        }

        $password = '';
        if (!empty($this->request->getPost('encrypt'))) {
            $password = (string)$this->request->getPost('encrypt_password');
            if (trim($password) === '') {
                $this->response->setStatusCode(400);
                return ['status' => 'failed', 'message' => gettext('A non-empty encryption password is required.')];
            }
        }

        $data = @file_get_contents('/conf/config.xml');
        if ($data === false) {
            $this->response->setStatusCode(500);
            return ['status' => 'failed', 'message' => gettext('Could not read configuration file.')];
        }

        if (empty($this->request->getPost('donotbackuprrd'))) {
            $rrd_data_xml = (new Backend())->configdRun('system config export_rrd');
            if ($rrd_data_xml === '') {
                $this->response->setStatusCode(500);
                return ['status' => 'failed', 'message' => gettext('Failed to export RRD data.')];
            }
            $data = str_replace('</opnsense>', $rrd_data_xml . '</opnsense>', $data);
        }

        if (!empty($this->request->getPost('encrypt'))) {
            $data = (new Local())->encrypt($data, $password);
            if ($data === null) {
                $this->response->setStatusCode(500);
                return ['status' => 'failed', 'message' => gettext('Failed to encrypt configuration file.')];
            }
        }

        $config = Config::getInstance()->object();
        $hostname = isset($config->system->hostname)
            ? (string)$config->system->hostname . '.' . (string)$config->system->domain
            : 'OPNsense';
        $name = 'config-' . $hostname . '-' . date('YmdHis') . '.xml';

        $this->response->setContentType('application/octet-stream');
        $this->response->setRawHeader("Content-Disposition: attachment; filename={$name}");
        $this->response->setRawHeader('Content-Length: ' . strlen($data));
        $this->response->setRawHeader('Pragma: private');
        $this->response->setRawHeader('Cache-Control: private, must-revalidate');
        $this->response->setContent($data);
        return null;
    }

    public function restoreAction()
    {
        $this->throwReadOnly();
        if (!$this->request->isPost()) {
            $this->response->setStatusCode(405);
            return ['status' => 'failed'];
        }
        if (!isset($_FILES['conffile']) || !is_uploaded_file($_FILES['conffile']['tmp_name'])) {
            return ['status' => 'failed', 'message' => gettext('No files uploaded')];
        }

        $data = file_get_contents($_FILES['conffile']['tmp_name']);
        if (empty($data)) {
            return ['status' => 'failed', 'message' => sprintf(gettext('Warning, could not read file %s'), $_FILES['conffile']['name'])];
        }

        if (!empty($this->request->getPost('decrypt'))) {
            $data = (new Local())->decrypt($data, (string)$this->request->getPost('decrypt_password'));
            if (empty($data)) {
                return ['status' => 'failed', 'message' => gettext('The uploaded file could not be decrypted.')];
            }
        }

        $post = $this->request->getPost();
        if (isset($post['restorearea']) && !is_array($post['restorearea'])) {
            $this->response->setStatusCode(400);
            return ['status' => 'failed', 'message' => gettext('Invalid restore area.')];
        }
        $params = [
            'data' => base64_encode($data),
            'restorearea' => $post['restorearea'] ?? [],
            'rebootafterrestore' => !empty($post['rebootafterrestore']),
            'keepconsole' => !empty($post['keepconsole']),
            'flush_history' => !empty($post['flush_history']),
            'username' => $this->getUserName(),
            'remote_addr' => $_SERVER['REMOTE_ADDR'] ?? ''
        ];

        $token = bin2hex(random_bytes(16));
        $paramfile = (new AppConfig())->application->tempDir . "/restore_{$token}.json";
        File::file_put_contents($paramfile, json_encode($params), 0600);

        $backend = new Backend();
        try {
            $response = json_decode(trim($backend->configdpRun('system config restore', [$token])), true);
        } finally {
            @unlink($paramfile);
        }

        if ($response !== null && ($response['status'] ?? '') === 'success') {
            if (!empty($response['reboot'])) {
                $backend->configdRun('system reboot', true);
            }
            return $response;
        }

        return $response ?? ['status' => 'failed', 'message' => gettext('The configuration could not be restored.')];
    }

    public function setupProviderAction($providerName)
    {
        $this->throwReadOnly();
        if (!$this->request->isPost()) {
            $this->response->setStatusCode(405);
            return ['status' => 'failed'];
        }

        $provider = (new \OPNsense\Backup\BackupFactory())->getProvider($providerName);
        if (!$provider) {
            return ['status' => 'failed', 'message' => gettext('Provider not found.')];
        }

        $providerSet = [];
        $post = $this->request->getPost();
        foreach ($provider['handle']->getConfigurationFields() as $field) {
            if ($field['type'] == 'file') {
                $providerSet[$field['name']] = (isset($_FILES[$field['name']]) && is_uploaded_file($_FILES[$field['name']]['tmp_name']))
                    ? file_get_contents($_FILES[$field['name']]['tmp_name'])
                    : null;
            } elseif ($field['type'] == 'checkbox') {
                $providerSet[$field['name']] = $post[$field['name']] ?? '';
            } else {
                $providerSet[$field['name']] = array_key_exists($field['name'], $post)
                    ? $post[$field['name']]
                    : ($field['value'] ?? '');
            }
        }

        $input_errors = $provider['handle']->setConfiguration($providerSet);
        if (count($input_errors) > 0) {
            return ['status' => 'failed', 'message' => implode(', ', $input_errors)];
        }

        $backend = new Backend();
        $backend->configdRun('template reload OPNsense/Cron');
        $backend->configdRun('cron restart');

        if ($provider['handle']->isEnabled()) {
            try {
                $filesInBackup = $provider['handle']->backup();
            } catch (\Exception $e) {
                return ['status' => 'failed', 'message' => $e->getMessage()];
            }
            if (count($filesInBackup) == 0) {
                return ['status' => 'success', 'message' => gettext('Saved settings, but remote backup returned no files.')];
            }
            return ['status' => 'success', 'message' => gettext('Backup successful. Current file list: ') . implode(', ', $filesInBackup)];
        }

        return ['status' => 'success', 'message' => gettext('Settings configured.')];
    }
}

