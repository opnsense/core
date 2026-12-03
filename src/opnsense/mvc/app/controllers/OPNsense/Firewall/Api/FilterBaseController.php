<?php

/*
 * Copyright (C) 2020-2026 Deciso B.V.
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

namespace OPNsense\Firewall\Api;

use OPNsense\Base\ApiMutableModelControllerBase;
use OPNsense\Base\FieldTypes\PortField;
use OPNsense\Base\UserException;
use OPNsense\Core\Backend;
use OPNsense\Core\Config;
use OPNsense\Core\Type;
use OPNsense\Firewall\Alias;
use OPNsense\Firewall\Category;
use OPNsense\Firewall\Util;

/**
 * Class FilterBaseController implements actions for various types
 * @package OPNsense\Firewall\Api
 */
abstract class FilterBaseController extends ApiMutableModelControllerBase
{
    protected static $internalModelName = 'filter';
    protected static $internalModelClass = 'OPNsense\Firewall\Filter';
    protected static $categorysource = null;

    /* shared fields to ignore in csv export */
    protected array $export_ignore = [
        'sort_order',
        'prio_group',
        'audit',
    ];

    /* store data for cached getters */
    private array $networks = [];
    private array $catcolors = [];
    private ?Category $categoryModel = null;

    private function getCategoryModel()
    {
        return $this->categoryModel ??= new Category();
    }

    /**
     * @param array $cats list of category ids
     * @return array list of meta arrays
     */
    protected function getCategoryColors(array $cats)
    {
        $result = [];
        $mdl = $this->getCategoryModel();

        foreach ($cats as $uuid) {
            if (isset($this->catcolors[$uuid])) {
                $result[] = $this->catcolors[$uuid];
                continue;
            }

            $node = $mdl->getNodeByReference('categories.category.' . $uuid);
            if ($node != null) {
                $this->catcolors[$uuid] = [
                    'color' => !$node->color->isEmpty() ? "#{$node->color->getValue()}" : '',
                    'name'  => $node->name->getValue(),
                    'uuid'  => $uuid,
                ];

                $result[] = $this->catcolors[$uuid];
            }
        }

        return $result;
    }

    /**
     * @param string $names comma seperated list of network items
     * @return array list of meta arrays
     */
    protected function getNetworks($names)
    {
        $result = [];

        /* As we are rendering MVC and legacy content, we can't use the descriptions from the fieldtypes */
        if (empty($this->networks)) {
            $nets = [
                'any' => gettext('any'),
                '(self)' => gettext('This Firewall'),
            ];

            foreach (Config::getInstance()->object()->interfaces->children() as $ifname => $ifdetail) {
                $descr = htmlspecialchars(!empty($ifdetail->descr) ? $ifdetail->descr : strtoupper($ifname));
                $nets[$ifname] = sprintf(gettext('%s network'), $descr);
                if (!empty($ifdetail->if)) {
                    /* some automatic rules use device names */
                    $nets[(string)$ifdetail->if] = sprintf(gettext('%s network'), $descr);
                    $nets[sprintf('(%s:network)', $ifdetail->if)] = sprintf(gettext('%s network'), $descr);
                    $nets[sprintf('(%s)', $ifdetail->if)] = sprintf(gettext('%s address'), $descr);
                    $nets[sprintf('(%s:0)', $ifdetail->if)] = sprintf(gettext('%s address'), $descr);
                }
                $nets["{$ifname}ip"] = sprintf(gettext('%s address'), $descr);
            }

            foreach ($nets as $key => $value) {
                $this->networks[$key] = [
                    'value' => $key,
                    '%value' => $value,
                    'isAlias' => false,
                    'description' => '',
                ];
            }

            /* create alias object for summary */
            Util::attachAliasObject(new Alias(true));
            foreach (Alias::getCachedData()['aliases']['alias'] ?? [] as $uuid => $alias) {
                $this->networks[$alias['name']] = [
                    // XXX 'uuid' is included for ui edit actions, uuid=null therefore means not editable.
                    'uuid' => Type::isUUID($uuid) ? $uuid : null,
                    'summary' => Util::aliasSummary($alias['name']),
                    'description' => $alias['description'],
                    'value' => $alias['name'],
                    '%value' => $alias['name'],
                    'isAlias' => true,
                ];
            }
        }

        foreach (array_map('trim', explode(',', $names)) as $name) {
            /* Render PF alias references using the same metadata as model aliases. */
            $name = trim($name, '$<>');
            if (isset($this->networks[$name])) {
                $result[] = $this->networks[$name];
            } else {
                /* unknown type (e.g. address or port) */
                $result[] = [
                    'value' => $name,
                    '%value' => $name,
                    'isAlias' => false,
                    'description' => '',
                ];
            }
        }

        return $result;
    }


    /**
     * list categories and usage
     * @return array
     */
    public function listCategoriesAction()
    {
        $response = ['rows' => []];
        $catcount = [];
        if (!empty(static::$categorysource)) {
            $node = $this->getModel();
            foreach (explode('.', static::$categorysource) as $ref) {
                $node = $node->$ref;
            }
            foreach ($node->iterateItems() as $item) {
                if (!empty((string)$item->categories)) {
                    foreach (explode(',', (string)$item->categories) as $cat) {
                        if (!isset($catcount[$cat])) {
                            $catcount[$cat] = 0;
                        }
                        $catcount[$cat] += 1;
                    }
                }
            }
        }
        foreach ((new Category())->categories->category->iterateItems() as $key => $category) {
            $response['rows'][] = [
                "uuid" => $key,
                "name" => (string)$category->name,
                "color" => (string)$category->color,
                "used" => isset($catcount[$key]) ? $catcount[$key] : 0
            ];
        }
        array_multisort(array_column($response['rows'], "name"), SORT_ASC, SORT_NATURAL, $response['rows']);

        return $response;
    }

    /**
     * list of available network options
     * @return array
     */
    public function listNetworkSelectOptionsAction()
    {
        $networks = [];
        $aliases = [];
        $result = [
            'single' => [
                'label' => gettext('Single host or Network'),
            ],
            'aliases' => [
                'label' => gettext('Aliases'),
                'items' => [],
            ],
            'networks' => [
                'label' => gettext('Networks'),
                'items' => [
                    'any' => gettext('any'),
                    '(self)' => gettext('This Firewall'),
                ]
            ]
        ];

        foreach ((Config::getInstance()->object())->interfaces->children() as $ifname => $ifdetail) {
            $descr = htmlspecialchars(!empty($ifdetail->descr) ? $ifdetail->descr : strtoupper($ifname));
            $networks[$ifname] = sprintf(gettext('%s network'), $descr);
            if (!isset($ifdetail->virtual)) {
                $networks["{$ifname}ip"] = sprintf(gettext('%s address'), $descr);
            }
        }

        foreach (Alias::getCachedData()['aliases']['alias'] ?? [] as $alias) {
            switch ($alias['type']) {
                case 'internal': /* currently only used for legacy bindings, align with legacy_list_aliases() usage */
                case 'port': /* we are only looking for networks and addresses only */
                    break;
                default:
                    $aliases[$alias['name']] = $alias['name'];
                    break;
            }
        }

        natcasesort($networks);
        natcasesort($aliases);

        $result['networks']['items'] += $networks;
        $result['aliases']['items'] += $aliases;

        return $result;
    }

    /**
     * list of available port options
     * @return array
     */
    public function listPortSelectOptionsAction()
    {
        $aliases = [];
        $result = [
            'single' => [
                'label' => gettext('Single port or range'),
            ],
            'aliases' => [
                'label' => gettext('Aliases'),
                'items' => [],
            ],
            'ports' => [
                'label' => gettext('Ports'),
                'items' => [
                    '' => gettext('any'),
                ],
            ],
        ];

        foreach (Alias::getCachedData()['aliases']['alias'] ?? [] as $alias) {
            switch ($alias['type']) {
                case 'port':
                    $aliases[$alias['name']] = $alias['name'];
                    break;
                default:
                    break;
            }
        }

        natcasesort($aliases);

        $result['aliases']['items'] += $aliases;

        /*
         * XXX Eventually it might make more sense to instantate the
         * actual protocol fields of the rules in order to get the full
         * list of options in one go (modifying the model XML to
         * automatically get the correct values).
         */
        $skip_ports = array_map('strtolower', array_values($aliases));
        foreach (PortField::getWellKnown() as $service => $port) {
            if (in_array($service, $skip_ports)) {
                continue;
            }
            $result['ports']['items'][$service] = sprintf('%s (%s)', strtoupper($service), $port);
        }


        return $result;
    }

    public function applyAction()
    {
        if ($this->request->isPost()) {
            return ['status' => (new Backend())->configdRun('filter reload skip_alias')];
        } else {
            return ['status' => 'error'];
        }
    }

    /**
     * Moves the selected rules so that they appear immediately before the target rule.
     *
     * Uses integer gap numbering to update the sequence for only the moved rules.
     * Surrounding rules will be renumbered within the selected range to prevent movements causing overlaps,
     * but try to keep the changes as minimal as possible.
     *
     * @param string $selected_uuids    Comma-separated UUIDs of the rules to be moved.
     * @param string $target_uuid       The UUID of the target rule (the rule before which the selected rule is to be placed).
     * @param string $node_reference    Node reference prefix, e.g. "onetoone.rule".
     * @param string $sort_key          Sort key field, e.g. "sequence".
     * @param string|null $group_key    Optional field restricting moves to rules in the same group, e.g. "prio_group".
     * @return array Returns ["status" => "ok"] on success, throws a UserException otherwise.
     */
    public function moveRuleBeforeBase($selected_uuids, $target_uuid, $node_reference, $sort_key, $group_key = null)
    {
        if (!$this->request->isPost()) {
            return ["status" => "error", "message" => gettext("Invalid request method")];
        }

        /* XXX: The step size is arbitrary, but keep in mind MaximumValue of sequence in model and the step size in the FilterSequenceField */
        $step = 50;
        $uuids = array_values(array_filter(explode(',', $selected_uuids), 'strlen'));
        $count = count($uuids);

        /* Validations */
        if (!$count || $count !== count(array_unique($uuids))) {
            throw new UserException(gettext("Invalid rule selection."));
        }
        if ($count > $step) {
            throw new UserException(sprintf(gettext("A maximum of %d rules can be moved at once."), $step));
        }
        if (in_array($target_uuid, $uuids, true)) {
            throw new UserException(gettext("Cannot move rule to the same spot as a currently selected rule."));
        }

        $model = $this->getModel();
        $target = $model->getNodeByReference($node_reference . '.' . $target_uuid);
        if ($target === null) {
            throw new UserException(gettext("Target rule not found."));
        }

        $selected = [];
        foreach ($uuids as $uuid) {
            $node = $model->getNodeByReference($node_reference . '.' . $uuid);
            if ($node === null) {
                throw new UserException(gettext("Selected rule not found."));
            }
            if ($group_key !== null && !$node->$group_key->isEqual($target->$group_key)) {
                throw new UserException(gettext("Cannot move rules between priority groups."));
            }
            $selected[$uuid] = $node;
        }

        /* Find the target while ignoring the selected rules. */
        $previous = null;
        $start = null;
        $next = null;
        $sort_keys = $group_key === null ? [$sort_key] : [$group_key, $sort_key];

        foreach ($model->getNodeByReference($node_reference)->sortedBy($sort_keys) as $record) {
            if ($group_key !== null && !$record->$group_key->isEqual($target->$group_key)) {
                continue;
            }

            $uuid = $record->getAttribute('uuid');
            if (isset($selected[$uuid])) {
                continue;
            }

            if ($start === null) {
                if ($uuid !== $target_uuid) {
                    $previous = $record->$sort_key->asInt();
                    continue;
                }

                /* Use the existing gap if it fits the entire selection. */
                $start = ($previous ?? 0) + 1;
                if ($record->$sort_key->asInt() >= $start + $count) {
                    break;
                }

                /* Otherwise reserve space and shift collisions forward. */
                $start = $previous === null ? 1 : $previous + $step;
                $next = $start + $step;
            }

            if ($record->$sort_key->asInt() >= $next) {
                break;
            }

            $record->$sort_key = (string)$next;
            $next += $step;
        }

        /* Assign consecutive sequences in the order supplied by selected_uuids. */
        foreach ($selected as $node) {
            $node->$sort_key = (string)$start++;
        }

        $this->save();
        return ["status" => "ok"];
    }

    /**
     * Toggle the "log" flag of a rule.
     *
     * @param string $uuids            UUID(s) of the rules to update, comma-separated for batching.
     * @param string $log              New log value ("0" or "1").
     * @param string $node_reference   Node reference prefix, e.g. "onetoone.rule".
     * @return array                   ["status" => "ok"] on success, throws UserException otherwise.
     */
    protected function toggleRuleLogBase($uuids, $log, $node_reference)
    {
        if (!$this->request->isPost()) {
            return ['status' => 'error', 'message' => gettext('Invalid request method')];
        }

        Config::getInstance()->lock();
        $mdl = $this->getModel();
        foreach (explode(',', $uuids) as $uuid) {
            $node = $mdl->getNodeByReference($node_reference . '.' . $uuid);

            if ($node === null) {
                throw new UserException(gettext('Rule not found'));
            }

            $node->log = $log;
        }
        $this->save();

        return ['status' => 'ok'];
    }

    /**
     * Increment the sequence when cloning a rule
     */
    protected function setCopySequence(array $result): array
    {
        if ($this->request->get('fetchmode') === 'copy' && !empty($result['rule'])) {
            $result['rule']['sequence'] = (int)$result['rule']['sequence'] + 1;
        }

        return $result;
    }

    /**
     * Export a rule collection as CSV.
     *
     * @param string $node_reference: Model node reference to export, e.g. "rules.rule"
     * @param array $ignored_fields: List of fields to omit from the exported CSV, e.g. "sort_order" as its a volatile field
     * @param array $alias_fields: List of fields whose stored value is an alias UUID
     *                             but should be exported as the alias name instead, e.g. "overload" table
     * @return void
     */
    protected function downloadRulesBase($node_reference, array $ignored_fields = [], array $alias_fields = [])
    {
        if (!$this->request->isGet()) {
            return;
        }

        /* categories have unique names, export names instead of ids so we can easily map them on other targets */
        $categories = [];
        foreach ((new Category())->categories->category->iterateItems() as $key => $category) {
            $categories[$key] = $category->name->getValue();
        }

        $aliases = [];
        if (!empty($alias_fields)) {
            foreach ((new Alias())->aliases->alias->iterateItems() as $key => $alias) {
                $aliases[$key] = $alias->name->getValue();
            }
        }

        $node = $this->getModel();
        foreach (explode('.', $node_reference) as $ref) {
            $node = $node->$ref;
        }

        $ignored_fields = array_merge($this->export_ignore, $ignored_fields);

        $this->exportCsv($node->asRecordSet(
            false,
            $ignored_fields,
            function ($node, $record) use ($categories, $aliases, $alias_fields) {
                if (!empty($record['categories'])) {
                    $cats = [];
                    foreach (explode(',', $record['categories']) as $key) {
                        if (isset($categories[$key])) {
                            $cats[] = $categories[$key];
                        }
                    }
                    $record['categories'] = implode(',', $cats);
                }

                foreach ($alias_fields as $field) {
                    if (!empty($record[$field]) && isset($aliases[$record[$field]])) {
                        $record[$field] = $aliases[$record[$field]];
                    }
                }

                return array_merge(['@uuid' => $node->getAttribute('uuid')], $record);
            }
        ));
    }

    protected function uploadRulesBase($node_reference, array $ignored_fields = [], array $alias_fields = [])
    {
        if (!$this->request->isPost() || !$this->request->hasPost('payload')) {
            return ['status' => 'failed'];
        }

        /* categories have unique names, need to map them to uuids */
        $categories = [];
        foreach ((new Category())->categories->category->iterateItems() as $key => $category) {
            $categories[$category->name->getValue()] = $key;
        }

        $aliases = [];
        if (!empty($alias_fields)) {
            foreach ((new Alias())->aliases->alias->iterateItems() as $key => $alias) {
                $aliases[$alias->name->getValue()] = $key;
            }
        }

        $ignored_fields = array_merge($this->export_ignore, $ignored_fields);

        return $this->importCsv(
            $node_reference,
            $this->request->getPost('payload'),
            ['@uuid'],
            function (&$record) use ($categories, $aliases, $alias_fields, $ignored_fields) {
                if (!empty($record['categories'])) {
                    /* only map what we know, ignore the rest */
                    $cats = [];
                    foreach (explode(',', $record['categories']) as $key) {
                        if (isset($categories[$key])) {
                            $cats[] = $categories[$key];
                        }
                    }
                    $record['categories'] = implode(',', $cats);
                }

                foreach ($alias_fields as $field) {
                    if (!empty($record[$field]) && isset($aliases[$record[$field]])) {
                        $record[$field] = $aliases[$record[$field]];
                    }
                }

                foreach ($ignored_fields as $field) {
                    unset($record[$field]);
                }
            }
        );
    }
}
