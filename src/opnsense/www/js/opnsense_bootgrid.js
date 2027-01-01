/*
 * Copyright (C) 2025-2026 Deciso B.V.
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

$.fn.bootgrid = function(option, ...args) {
    let ret;

    this.each(function() {
        const $el = $(this);
        let instance = $el.data('UIBootgrid');

        if (typeof option === 'object' || option === undefined) {
            // Caller instantiated jQuery bootgrid directly, unsupported
            return;
        }

        if (typeof option === 'string' && instance && typeof instance[option] === 'function') {
            // pass legacy bootgrid calls to new UIBootgrid implementation
            ret = instance[option](...args);
            return false;
        }
    });

    return ret !== undefined ? ret : this;
}

$.fn.UIBootgrid = function(params) {
    let id = this.attr('id');
    const $original = this;
    // while we have the element, figure out:
    // - if we're in a responsive container before removing it
    //   this determines whether rows should break to a newline or overflow (ellipsis)
    let responsive = $original.parents('.table-responsive').length > 0;
    if (params?.options?.responsive ?? false) {
        responsive = params.options.responsive;
    }
    (params.options ??= {}).responsive = responsive;

    // - parse the columns
    let cols = {};
    let firstHeadRow = $original.find("thead > tr").first();
    firstHeadRow.children().each((i, col) => {
        let $col = $(col);
        let data = $col.data();
        let width = null;
        if (data.width !== undefined && data.width !== '') {
            // intentionally ignore data.visible here so there is a value to go to
            let isNumber = /^-?\d+(\.\d+)?$/.test(data.width);
            if (!isNumber) {
                // assume the value is a proper CSS unit, but add a margin to be safe
                $col.css({width: data.width});
                width = parseFloat($col.outerWidth()) + 5.0;
            } else {
                width = parseFloat(data.width);
            }
        }

        cols[data.columnId] = {
            data: data,
            label: $col.text(),
            width: width
        }
    });

    // Before replacing the element, search for custom grid commands so we don't
    // lose their event bindings and data.
    let customCommands = $original.find('tfoot td').children().not('[data-action]').detach();

    const $replacement = $('<div>').attr('id', id);
    $original.replaceWith($replacement);

    let bg = new UIBootgrid(id).translateCompatOptions(params, $original, cols, customCommands).initialize();

    // store the instance so calls to $.bootgrid(...) are wired to the new implementation
    $replacement.data('UIBootgrid', bg);

    return $replacement;
}

$.fn.UIBootgrid.translations = {};

class UIBootgrid {
    constructor(id, options = {}, crud = {}, tabulatorOptions = {}) {
        // wrapper-specific state variables
        this.id = id;
        this.$element = $(`#${id}`);
        this.table = null;
        this.searchPhrase = "";
        this.searchTimer = null;
        this.curRowCount = null;
        this.navigationRendered = false;
        this.pageHeight = null;
        this.tableHeight = null;
        this.tableInitialized = false;
        this.isResizing = false;
        this.totalKnown = false;
        this.paginationTotal = undefined;
        this.persistence = false;
        this.persistenceID = `${window.location.pathname}#${this.id}`;
        this.dataAvailable = false;
        this.customCommands = null;
        this.loading = true;
        this.groupStorageKey = `tabulator-${this.persistenceID}-openGroups`;
        this.rememberedGroupKeys = new Set(JSON.parse(localStorage.getItem(this.groupStorageKey) || '[]'));
        this.treeStorageKey = `tabulator-${this.persistenceID}-openTree`;
        this.rememberedTreeIds = new Set(JSON.parse(localStorage.getItem(this.treeStorageKey) || '[]'));
        this.isVisible = false;
        this.scrollPos = 0;
        this.isScrolling = false;
        this.scrollEndTimer = null;
        this.cellCommandHandler = this._onCellCommand.bind(this);
        this.addButton = false;
        this.deleteSelectedButton = false;
        this.asyncDataSources = new Map();
        this.asyncDataColumns = new Map();

        // wrapper-specific options
        this.options = {
            disableScroll: false,
            sorting: true,
            rowCount: [50, 100, 200, 500, 1000, true],
            remoteGridView: false, // parse gridview from <thead> or via ajax?
            formatters: {
                ...this._internalFormatters()
            }, // formatter callback functions passed to column definitions
            headerFormatters: {},
            statusMapping: {},
            sorters: {
                ...this._internalSorters()
            },
            requestHandler: (request) => request,
            responseHandler: (response) => response,
            datakey: 'uuid', // Only used for command button identification
            resetButton: true,
            searchSettings: {
                delay: 1000
            },
            navigation: true,
            ajax: true,
            ajaxConfig: {
                method: "POST",
                dataType: "json",
                headers: {
                    "Content-type": 'application/json;charset=utf8',
                }
            },
            responsive: false,
            onBeforeRenderDialog: null,
            commands: {}, //additional registered commands
            virtualDOM: false,
            selection: true,
            multiSelect: true,
            selectionOrder: false,
            batchToggle: true,
            batchToggleSize: 40,
            batchDelete: true,
            batchDeleteSize: 40,
            stickySelect: false,
            rowSelect: false,
            triggerEditFor: null,
            static: false, // no persistent storage, no resizable columns
            bottomReserveElement: null,
            asyncDataSources: {},
            ...options
        };

        this.crud = crud

        // compatibility options mapped to tabulator options through translateCompatOptions()
        this.compatOptions = {};
        this.$compatElement = null;
        this.compatColumns = null;

        // passed directly to tabulator
        this.tabulatorOptions = tabulatorOptions;
        this.translations = {
            add: 'Add',
            deleteSelected: 'Delete selected',
            edit: 'Edit',
            disable: 'Disabled',
            enable: 'Enable',
            delete: 'Delete',
            info: 'Info',
            clone: 'Clone',
            all: 'All',
            search: 'Search',
            clearSearch: 'Clear search',
            removeWarning: 'Remove selected item(s)?',
            noresultsfound: 'No results found!',
            refresh: 'Refresh',
            ...$.fn.UIBootgrid.translations /* Passed in from default.volt */
        };

        this.placeholder = $(`<span id="${this.id}-placeholder" class="bootgrid-placeholder"></span>`);

        // wrapper-specific single version of truth of table layout
        this.gridView = null;
    }

    initialize() {
        this.persistence = localStorage.getItem(`tabulator-${this.persistenceID}-persistence`);
        if (!this.persistence || this.options.static) {
            // If the user didn't change anything on the table, assume we start blank
            this._setPersistence(false);
        }

        if (this.options.triggerEditFor) {
            this.command_edit(null, null, this.options.triggerEditFor);
        }

        this._parseGridView();
        this._initializeAsyncDataSources();
        this._constructTable();
        this._registerEvents();
        this._renderActionBar();

        return this;
    }

    /**
    * convert old-style UIBootgrid (and jQuery bootgrid) options.
    * The original defaults are already mapped to defaults in tabulatorDefaults()
    *
    * This function modifies this.compatOptions if options can be directly included in Tabulator.
    * Otherwise, this.options is modified for wrapper-specific implementations (i.e. rowCount, requestHandler).
    */
    translateCompatOptions(compatOptions, $table, columns, customCommands) {
        this.compatColumns = columns;
        this.$compatElement = $table;
        let bootGridOptions = compatOptions.options;
        this.options.applyScope = bootGridOptions?.applyScope;

        if (!(bootGridOptions?.ajax ?? true)) {
            this.options.ajax = false;
            // unset all remote facilities
            this.compatOptions['sortMode'] = 'local';
            this.compatOptions['paginationMode'] = 'local';
            this.compatOptions['filterMode'] = 'local';
        } else {
            this.compatOptions['ajaxURL'] = compatOptions.search;
        }

        if (bootGridOptions?.selection ?? true) {
            this.compatOptions['selectableRows'] = "highlight";
            if (!(bootGridOptions?.multiSelect ?? true)) {
                this.options.multiSelect = false;
            }

            if (bootGridOptions?.rowSelect ?? false) {
                this.options.rowSelect = true;
                this.compatOptions['selectableRows'] = 1;
                if (this.options.multiSelect) this.compatOptions['selectableRows'] = true;
            }
        } else {
            this.options.selection = false;
            this.options.multiSelect = false;
             // remove checkbox select column
            this.compatOptions['rowHeader'] = null;
        }

        this.options.batchToggle = bootGridOptions?.batchToggle ?? true;
        this.options.batchToggleSize = bootGridOptions?.batchToggleSize ?? 40;
        this.options.batchDelete = bootGridOptions?.batchDelete ?? true;
        this.options.batchDeleteSize = bootGridOptions?.batchDeleteSize ?? 40;
        this.options.selectionOrder = bootGridOptions?.selectionOrder ?? false;

        if (bootGridOptions?.stickySelect ?? false) {
            this.options.stickySelect = true;
        }

        if (bootGridOptions?.triggerEditFor ?? null) {
            this.options.triggerEditFor = bootGridOptions.triggerEditFor;
        }

        // navigation, determines whether actionbar, pagination and footer is rendered
        if ((bootGridOptions?.navigation ?? 3) === 0) {
            this.options.navigation = false;
        }

        if (bootGridOptions?.rowCount ?? false) {
            // -1 signified "all" previously. rowCount and paginationSize are handled in this wrapper
            this.options.rowCount = bootGridOptions.rowCount.map(item => item === -1 ? true : item);
        }

        if (bootGridOptions?.initialSearchPhrase ?? false) {
            this.searchPhrase = bootGridOptions.initialSearchPhrase;
        }

        if (bootGridOptions?.ajaxSettings ?? false) {
            if (bootGridOptions.ajaxSettings?.contentType) {
                this.options.ajaxConfig.headers['Content-type'] = bootGridOptions.ajaxSettings.contentType;
            }

            if (bootGridOptions.ajaxSettings?.dataType) {
                this.options.ajaxConfig.dataType = bootGridOptions.ajaxSettings.dataType
            }
        }

        if (bootGridOptions?.requestHandler ?? false) {
            this.options.requestHandler = bootGridOptions.requestHandler;
        }

        if (bootGridOptions?.responseHandler ?? false) {
            this.options.responseHandler = bootGridOptions.responseHandler;
        }

        if (bootGridOptions?.searchSettings ?? false) {
            if (bootGridOptions.searchSettings?.delay) {
                this.options.searchSettings.delay = bootGridOptions.searchSettings.delay;
            }
        }

        const datakey = compatOptions?.datakey || bootGridOptions?.datakey;
        if (datakey) {
            // datakey can come from top-level object for legacy reasons
            this.options.datakey = datakey;
        }

        if (bootGridOptions?.onBeforeRenderDialog) {
            this.options.onBeforeRenderDialog = bootGridOptions.onBeforeRenderDialog;
        }

        if (!(bootGridOptions?.sorting ?? true)) {
            this.options.sorting = false;
        }

        if (bootGridOptions?.static ?? false) {
            this.options.static = true;
            this.compatOptions['resizable'] = false;
            this.compatOptions['persistence'] = false;
        }

        if (bootGridOptions?.bottomReserveElement) {
            const target = bootGridOptions.bottomReserveElement;
            if (typeof target === 'string') {
                this.options.bottomReserveElement = document.querySelector(target);
            } else if (target instanceof Element) {
                this.options.bottomReserveElement = target;
            } else if (target.jquery && target.length) {
                this.options.bottomReserveElement = target[0];
            }
        } else {
            this.options.bottomReserveElement = document.querySelector('.grid-bottom-reserve');
        }

        this.options.asyncDataSources = bootGridOptions?.asyncDataSources ?? {};

        if (compatOptions.get) this.crud.get = compatOptions.get;
        if (compatOptions.set) this.crud.set = compatOptions.set;
        if (compatOptions.add) this.crud.add = compatOptions.add;
        if (compatOptions.del) this.crud.del = compatOptions.del;
        if (compatOptions.info) this.crud.info = compatOptions.info;
        if (compatOptions.toggle) this.crud.toggle = compatOptions.toggle;

        // any additional commands?
        if (compatOptions.commands) {
            this.options.commands = compatOptions.commands;
        }

        // check if add / delete buttons are present
        let add = this.$compatElement.find("*[data-action=add]");
        let del = this.$compatElement.find("*[data-action=deleteSelected]");

        if (add.length > 0) {
            this.addButton = true;
        }

        if (del.length > 0) {
            this.deleteSelectedButton = true;
        }

        // in the same context: check if there are other buttons defined
        this.customCommands = customCommands;

        // convert old-style formatters
        for (const [key, formatterFn] of Object.entries(bootGridOptions?.formatters ?? {})) {
            this.options.formatters[key] = (cell, formatterParams, onRendered) => {
                let def = cell.getColumn().getDefinition();
                let column = {
                    id: def.field,
                    visible: def.visible
                };

                // wrap onRendered so we can provide the cell object
                const cb = (fn) => {
                    onRendered(() => fn(cell));
                };

                // always execute _onCellRendered
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                })

                return formatterFn(column, this._asyncFormatterData(cell), cb);
            }
        }

        // convert header formatters
        for (const [key, formatterFn] of Object.entries(bootGridOptions?.headerFormatters ?? {})) {
            this.options.headerFormatters[key] = (cell, formatterParams, onRendered) => {
                let def = cell.getColumn().getDefinition();
                let column = {
                    id: def.field,
                    visible: def.visible,
                    title: def.title
                };

                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                })

                return formatterFn(column);
            }
        }

        this.options.statusMapping = bootGridOptions?.statusMapping ?? {};


        this.options.sorters = {...this.options.sorters, ...bootGridOptions?.sorters ?? {}};

        // Detect if old bootgrid was of 'responsive' type, meaning:
        // - overflow: inherit !important
        // - white-space : inherit !important
        //
        // which allows for newlines in the table (such as log files)
        //
        // otherwise:
        // - text-overflow: ellipsis;
        // - white-space: nowrap
        // - overflow: hidden

        this.options.responsive = bootGridOptions?.responsive ?? false;

        // We set the virtualDOM rendering mode off by default,
        // but if there are pages where we expect this will speed up rendering a lot,
        // those pages can set 'virtualDOM: true' to force this (i.e. log pages).
        // These pages must implement any event handlers for cells
        // in the formatter, not on the "loaded" event. If such elements include the 'bootgrid-tooltip' class,
        // tooltips will automatically be activated when dynamically inserted into the DOM. If such elements
        // include any of the 'command-*' classes, these elements will be linked to the default commands
        this.options.virtualDOM = bootGridOptions?.virtualDOM ?? false;
        if (this.options.virtualDOM) {
            this.compatOptions['renderVertical'] = 'virtual';
        }

        if (bootGridOptions?.disableScroll ?? false) {
            this.options.disableScroll = true;
            this.compatOptions['height'] = false;
        }

        this.tabulatorOptions = compatOptions.tabulatorOptions ??= {};

        return this;
    }

    normalizeRowHeight() {
        this.table.getRows().forEach(row => {
            row.normalizeHeight();
        });
    }

    _parseGridView() {
        let result = {};
        if (this.options.remoteGridView) {
            throw new Error('fetching remote grid view not yet implemented');
        } else {
            if (!this.$compatElement || !this.compatColumns) {
                throw new Error('unable to parse table headers, no table element or column structure provided');
            }

            for (const [colId, val] of Object.entries(this.compatColumns)) {
                let data = val.data;

                for (const [option, value] of Object.entries(data)) {
                    data[option] = value === '' ? null : value;
                }

                if (data.type && data.type in this.options.formatters && data.type !== 'boolean') {
                    // "data-type" set on headers are converted to formatters
                    data.formatter = data.type;
                }

                result[colId] = {
                    id: colId,
                    label: val.label,
                    style: data.cssClass ?? '',
                    sorter: data.sorter ?? null,
                    formatter: data.formatter ?? null,
                    headerFormatter: data.headerFormatter ||
                                    !(Object.getOwnPropertyNames(Object.prototype).includes(data.columnId)) &&
                                    data.columnId in this.options.headerFormatters ?
                                    data.columnId : null,
                    visible: data.visible ?? true,
                    sequence: data.sequence ?? null,
                    width: val.width,
                    minWidth: data.minWidth || 80,
                    maxWidth: data.maxWidth ?? null,
                    editable: false,
                    sortable: data.sortable ?? true,
                    selectable: data.selectable ?? true,
                }
            }
        }

        this.gridView = result;
    }

    _translate(key, ctx = {}) {
        // resolve (formatted) translations
        let template = this.translations[key];
        if (!template) {
            console.error('No translation found for key ' + key);
            return;
        }
        return template.replace(/{{ctx\.(\w+)}}/g, (_, key) => key in ctx ? ctx[key] : '');
    }

    /**
     *
     * @returns array of column objects in tabulator-format based on this.gridView and this.options
     */
    _parseColumns() {
        let result = [];

        for (const [key, field] of Object.entries(this.gridView)) {
            let col = {};
            if (field.id === 'commands') {
                col = {
                    visible: field.visible,
                    formatter: this.options.formatters['commands'] ?? null,
                    title: field.label,
                    resizable: false,
                    sequence: field.sequence ?? null,
                    // If a touchscreen is detected, unfreeze commands (most likely small device/tablet)
                    frozen: !window.matchMedia('(any-pointer: coarse)').matches,
                    headerSort: false,
                    headerHozAlign: "center",
                    selectable: true
                };

                if (!field.width) {
                    field.width = '100';
                }
            } else {
                if (Object.getOwnPropertyNames(Object.prototype).includes(field.id)) {
                    // internally, tabulator reassigns the column IDs to a regular object,
                    // since a regular object contains some reserved keywords, account for these
                    // by providing a header formatter
                    field.headerFormatter = field.id;
                    this.options.headerFormatters[field.headerFormatter] = (column) => {
                        return column.getColumn().getDefinition().title;
                    }
                }

                let titleFormatter = this.options.headerFormatters[field?.headerFormatter] ?? null;
                const asyncSource = this.asyncDataColumns.get(field.id);
                if (asyncSource) {
                    titleFormatter = this._asyncHeaderFormatter(asyncSource, titleFormatter, field.label);
                }

                col = {
                    visible: field.visible,
                    editable: field.editable,
                    // XXX passes unsanitized HTML, which may be of concern if the cell is editable in the future
                    formatter: this.options.formatters[field?.formatter] ?? this.options.formatters['default'],
                    sorter: this.options.sorters[field.sorter] ?? null,
                    title: field.label,
                    titleFormatter: titleFormatter,
                    field: field.id,
                    resizable: !this.options.static,
                    sequence: field.sequence ?? null,
                    headerSort: this.options.sorting && field.sortable !== false,
                    cssClass: this.options.responsive ? 'opnsense-bootgrid-responsive' : '',
                    variableHeight: true,
                    userDefinedWidth: false,
                    selectable: field.selectable,
                };
            }

            if (field.width && !col.resizable) {
                // lock the width in place
                col['minWidth'] = field.width;
                col['maxWidth'] = field.width;
            } else if (field.width) {
                col['userDefinedWidth'] = true;
                col['width'] = field.width;
            } else {
                if (field.minWidth) {
                    col['minWidth'] = field.minWidth;
                }
                if (field.maxWidth) {
                    col['maxWidth'] = field.maxWidth;
                }
            }

            result.push(col);
        }

        result.sort((a, b) => {
            if (a.sequence == null && b.sequence == null) return 0;
            if (a.sequence == null) return 1;
            if (b.sequence == null) return -1;
            return a.sequence - b.sequence;
        });

        result.forEach(item => delete item.sequence);

        return result;
    }

    _constructTable() {
        this.table = new Tabulator(`#${this.id}`, {
            ...this.tabulatorDefaults(),

            /* compatibility options */
            ...this.compatOptions,

            /* custom passed options */
            ...this.tabulatorOptions
        });
    }

    _destroyTable() {
        this.table.destroy();
        $(`#${this.id}-header`).remove();
        $(`#${this.id}`).replaceWith(this.$compatElement);
    }

    _setPersistence(value) {
        if (value && !this.options.static) {
            localStorage.setItem(`tabulator-${this.persistenceID}-persistence`, value);
            this.persistence = true;

            if (this.options.resetButton) {
                $(`#${this.id}-reset`).removeClass('fa-fw').addClass('fa-share-square').attr('title', this.translations.resetGrid);
            }
        } else {
            localStorage.removeItem(`tabulator-${this.persistenceID}-persistence`);
            Object.keys(localStorage)
                .filter(key =>
                    key.startsWith(`tabulator-${this.persistenceID}`) &&
                    !key.endsWith('-openGroups') // <-- keep groupBy state
                )
                .forEach(key => localStorage.removeItem(key));
            this.persistence = false;

            if (this.options.resetButton) {
                $(`#${this.id}-reset`).removeClass('fa-share-square').addClass('fa-fw');
            }
        }
    }

    _onDimensionChange() {
        if (this.$maximizeModal) {
            return;
        }

        const scrollbarGutterOffset = 16;
        const defaultHeight = 120;
        const minimumRowCount = 10;

        const tableEl = document.getElementById(this.id);
        const holderEl = tableEl?.querySelector(".tabulator-tableholder");

        if (!tableEl || !holderEl) return;

        const currentTotalHeight = tableEl.offsetHeight;
        const holderHeight = holderEl.offsetHeight;

        let nextContentHeight;
        let minimumHeight = defaultHeight;
        const visibleRows = this.table.getRows("visible");
        if (visibleRows.length > 0) {
            const rowsHeight = visibleRows.slice(0, minimumRowCount).reduce((height, row) => {
                return height + (row.getElement()?.offsetHeight || 0);
            }, 0);
            const headerHeight = tableEl.querySelector(".tabulator-header")?.offsetHeight || 0;
            const footerHeight = tableEl.querySelector(".tabulator-footer")?.offsetHeight || 0;
            minimumHeight = rowsHeight + headerHeight + footerHeight;
        }

        if (!this.dataAvailable && !this.loading && holderHeight > this.tableHeight) {
            nextContentHeight = minimumHeight;
        } else {
            const adjustedHeight = currentTotalHeight + (this.tableHeight - holderHeight);
            nextContentHeight = Math.min(adjustedHeight, this.pageHeight);
            nextContentHeight = Math.max(minimumHeight, nextContentHeight);
        }

        const nextHeight = nextContentHeight + scrollbarGutterOffset;

        if (Math.abs(currentTotalHeight - nextHeight) > 1) {
            this.table.setHeight(nextHeight);
        }
    }

    _scheduleDimensionChange() {
        if (this.isResizing) {
            return;
        }

        this.isResizing = true;
        requestAnimationFrame(() => {
            try {
                this._onDimensionChange();
            } finally {
                this.isResizing = false;
            }
        });
    }

    _registerEvents() {
        const bootgrid = this;
        this.$element.tooltip({
            selector: '.tabulator-cell .bootgrid-tooltip',
            container: 'body',
            trigger: 'hover',
            title: function () {
                const command = this.className.match(/command-([^\s]+)/)?.[1];
                const cmdobj = bootgrid._getCommands()[command] ?? null;
                const cell = $(this).closest('.tabulator-cell').data('bootgrid-cell');

                if (!command) {
                    return '';
                }

                if (!cmdobj?.title) {
                    console.error(`No tooltip match for command ${command}`);
                    return '';
                }

                if (typeof cmdobj.title === 'function') {
                    return cell ? cmdobj.title(cell) : '';
                }
                return cmdobj.title;
            }
        });

        if (this.options.selectionOrder) {
            this.table.on('rowSelectionChanged', (data, rows, selected, deselected) => {
                deselected.forEach((row) => {
                    $(row.getElement()).find('.bootgrid-selection-order').remove();
                });
                rows.forEach((row, index) => {
                    const $header = $(row.getElement()).find('.tabulator-row-header');
                    let $order = $header.find('.bootgrid-selection-order');
                    if ($order.length === 0) {
                        $order = $('<span>', {class: 'bootgrid-selection-order'}).prependTo($header);
                    }
                    $order.text(index + 1);
                });
            });
        }

        this.table.on('dataLoading', () => {
            this._getPlaceholder().html('');
            if (!this.navigationRendered) {
                this._renderFooter();
                this._populateColumnSelection();
                this.$element.trigger("load.rs.jquery.bootgrid", []);
                this.navigationRendered = true;
            }
        });

        this.table.on('dataLoading', () => {
            window.addEventListener('resize', debounce(() => {
                // this is mainly intended for scaling the width of the table if
                // the width of the window changes.
                this.table.redraw();
                this._scheduleDimensionChange();
            }));

            if (!this.options.ajax) {
                this.table.setPageSize(this.curRowCount);

                this.table.on("pageLoaded", (pageno) => {
                    this._onDataProcessed();
                })
            }

            this.tableInitialized = true;
        });

        this.table.on('dataProcessed', () =>  {
            this._onDataProcessed();
            this._loadAsyncDataSources();
        });

        this.table.on('dataChanged', debounce(() => {
            // debounce this so we catch the correct event if
            // data has been added (this event fires in rapid succession in this case,
            // but doesn't trigger dataProcessed at the end)
            this._onDataProcessed();
        }));

        const onMouseEnter = (e, cell) => {
            // tooltip when ellipsis is used (overflow on text elements without children)
            let el = cell.getElement();
            let $el = $(el);
            if ($el.hasClass('tabulator-col')) {
                // column header is structured a little different, get the right element first
                $el = $el.find('> .tabulator-col-content > .tabulator-col-title-holder > .tabulator-col-title');
            }
            if ($el[0].offsetWidth < $el[0].scrollWidth && !$el.attr('title') && $el.children(':not(br)').length == 0){
                $el.attr('title', $el.text()).tooltip({container: 'body', trigger: 'hover'}).tooltip('show');
            }
        }

        this.table.on('groupVisibilityChanged', (groupComponent, isVisible) => {
            const groupKey = groupComponent.getKey();
            if (isVisible) {
                this.rememberedGroupKeys.add(groupKey);
            } else {
                this.rememberedGroupKeys.delete(groupKey);
            }
            localStorage.setItem(this.groupStorageKey, JSON.stringify([...this.rememberedGroupKeys]));
        });

        const rememberTree = (row, open) => {
            const data = row.getData();
            const id = data[this.options.datakey];
            // maintain scroll position regardless of persistence state
            this._maintainScrollPosition(this.scrollPos);
            if (!data._persistence || !id) return;
            open ? this.rememberedTreeIds.add(id) : this.rememberedTreeIds.delete(id);
            localStorage.setItem(this.treeStorageKey, JSON.stringify([...this.rememberedTreeIds]));
            this._setPersistence(true);
        };

        this.table.on('dataTreeRowExpanded',  (row) => rememberTree(row, true));
        this.table.on('dataTreeRowCollapsed', (row) => rememberTree(row, false));

        this.table.on('headerMouseEnter', onMouseEnter)
        this.table.on('cellMouseEnter', onMouseEnter);

        this.table.on('rowSelected', (row) => {
            let findTreeRowByIndex = (targetIndex) => {
                let walk = (rows) => {
                    for (const row of rows) {
                        if (row.getIndex() === targetIndex) return row;
                        const children = row.getTreeChildren?.() || [];
                        const found = walk(children);
                        if (found) return found;
                    }
                    return false;
                }

                return walk(this.table.getRows());
            }

            if (!this.options.rowSelect) {
                /**
                 * Tabulator cannot find nested rows by index through getRow().
                 * Since "selected" only contains indices as strings, we
                 * define our own tree walk above to fetch the row component objects
                 * in order to deselect them.
                 */
                const selected = this.getSelectedRows();
                if (!this.options.multiSelect && selected.length > 1) {
                    const curRowId = row.getData()[this.options.datakey];
                    selected.forEach((r) => {
                        if (r !== curRowId) {
                            const potentiallyNestedRow = findTreeRowByIndex(r);
                            if (potentiallyNestedRow) potentiallyNestedRow.deselect();
                        }
                    });
                }
            }
            this.$element.trigger("selected.rs.jquery.bootgrid", [[row.getData()]]);
        });

        this.table.on('rowDeselected', (row) => {
            this.$element.trigger("deselected.rs.jquery.bootgrid", [[row.getData()]]);
        });

        this.table.on("rowSelectionChanged", debounce((data, rows, selected, deselected) => {
            // XXX debouncing this is a bit of a hack, but this function is run
            // for both the selection & deselection, while we only want to know
            // the last known action.
            if (this.options.stickySelect && data.length == 0) {
                this.table.selectRow(deselected[0].getData()[this.options.datakey]);
            }
        }));

        // Triggers to activate persistence
        this.table.on('columnResized', (column) => {
            column.getDefinition().userDefinedWidth = true;
            this._setPersistence(true);
        });
        this.table.on('headerClick', (e, column) => {
            if (this.options.sorting) {
                this._setPersistence(true);
            }
        });
        this.table.on('columnVisibilityChanged', (column, visible) => {
            if (!column._silentToggle) {
                this._setPersistence(true);
            }
        });
        this.table.on('columnMoved', (column, columns) => {
            this._setPersistence(true);
        });

        this.table.on('tableBuilt', () => {
            if (!this.options.disableScroll) {
                const pageTarget = $('main.page-content')[0];
                const tableTarget = $(`#${this.id} .tabulator-table`)[0];
                this.pageHeight = pageTarget.clientHeight;
                this.tableHeight = tableTarget.clientHeight;

                const pageObserver = new ResizeObserver(debounce((entries) => {
                    for (let entry of entries) {
                        const topDistance = document.getElementById(this.id).getBoundingClientRect().top;
                        let newHeight = entry.contentRect.height - topDistance;
                        if (this.options.bottomReserveElement) {
                            newHeight -= this.options.bottomReserveElement.getBoundingClientRect().height;
                        }

                        if (this.pageHeight != newHeight) {
                            this.pageHeight = newHeight;
                            this._onDimensionChange();
                        }
                    }
                }));
                pageObserver.observe(pageTarget);

                const tableObserver = new ResizeObserver(debounce((entries) => {
                    if (this.isScrolling) {
                        return;
                    }

                    for (let entry of entries) {
                        if (this.tableHeight != entry.contentRect.height) {
                            this.tableHeight = entry.contentRect.height;
                            this._onDimensionChange();
                        }
                    }
                }));
                tableObserver.observe(tableTarget);
            }

            // make sure we redraw the table as it enters the viewport (multiple tabbed grids)
            // since tabulator needs the page dimensions
            const intersectObserver = new IntersectionObserver((entries) => {
                entries.forEach(entry => {
                    const isVisible = entry.isIntersecting;
                    if (isVisible !== this.isVisible) {
                        this.isVisible = isVisible;
                        if (isVisible) {
                            this.table.redraw();
                            this._scheduleDimensionChange();
                        }
                    }
                });
            });

            intersectObserver.observe(this.$element[0]);
        });

        this.table.on('scrollVertical', (top) => {
            this.scrollPos = top;
            this.isScrolling = true;
            clearTimeout(this.scrollEndTimer);
            this.scrollEndTimer = setTimeout(() => {
                this.isScrolling = false;
            }, 100);
        });
        this.table.on('renderComplete', () => {
            // Tabulator's row-selection formatter has a hard-coded English aria-label.
            $(`#${this.id} input[aria-label="Select Row"]`).attr('aria-label', this.translations.selectRow || 'Select Row');
            /* tooltips may stick, remove them on redraw */
            $("div.tooltip.fade.top.in").remove();
        });
    }

    _renderFooter() {
        if (!this.options.navigation) {
            $(`#${this.id} > .tabulator-footer > .tabulator-footer-contents`).children().empty().text('');
        }

        this._renderFooterCommands();

        // swap page counter and paginator around (old look & feel).
        // we hook in before tableBuilt, but after dataLoading
        // since we know the footer is rendered at this point,
        // but we don't want to wait on the data before swapping
        // the UI elements around.
        if (this.options.navigation) {
            let a = $(`#${this.id} .tabulator-page-counter`)[0];
            let b = $(`#${this.id} .tabulator-paginator`)[0];
            var aparent = a.parentNode;
            var asibling = a.nextSibling === b ? a : a.nextSibling;
            b.parentNode.insertBefore(a, b);
            aparent.insertBefore(b, asibling);

            // replace pagination text
            $(`#${this.id} .tabulator-paginator button[data-page=first]`).html("&laquo;");
            $(`#${this.id} .tabulator-paginator button[data-page=prev]`).html("&lsaquo;");
            $(`#${this.id} .tabulator-paginator button[data-page=next]`).html("&rsaquo;");
            $(`#${this.id} .tabulator-paginator button[data-page=last]`).html("&raquo;");
        }
    }

    _onDataProcessed() {
        // remove active tooltips
        // note that this affects the whole page, but there is currently no way around this
        $('.tooltip:visible').hide();

        this.normalizeRowHeight();

        if (this.options.virtualDOM) {
            // redraw here to prevent pagination switches from breaking the virtualdom rendering process
            this.table.redraw();
        }

        if (this.table.getData().length == 0 && !this.loading) {
            this.dataAvailable = false;
            this._getPlaceholder().text(this.translations.noresultsfound);
        } else {
            this.dataAvailable = true;
        }

        // Check if the total amount of rows is known, if not, remove the "last page"
        let $last_btn = $(`#${this.id} .tabulator-paginator button[data-page=last]`);
        if (!this.totalKnown && this.options.ajax) {
            $last_btn.hide();
        } else {
            $last_btn.show();
        }

        // Tree does not have a groupStartOpen style hook, so we must restore expansion after data is loaded
        if (this.table.options.dataTree) {
            const queue = this.table.getRows();
            while (queue.length) {
                const row = queue.shift();
                const data = row.getData();
                const id = data[this.options.datakey];
                if (id && this.rememberedTreeIds.has(id)) {
                    row.treeExpand(); // no-op if already expanded
                }
                const kids = row.getTreeChildren();
                if (kids.length) queue.push(...kids);
            }
        }

        this._scheduleDimensionChange();

        // backwards compat
        this.$element.trigger("loaded.rs.jquery.bootgrid");
    }

    _onCellRendered(cell, formatterParams) {
        if (cell.getType() != "header" && !$.isEmptyObject(this.options.statusMapping)) {
            // XXX this fully assumes a row has a 'status' property
            $(cell.getElement()).addClass(this.options.statusMapping[cell.getData()['status']]);
        }

        const $cell = $(cell.getElement());
        $cell.data('bootgrid-cell', cell);

        let actions = $cell.find('[class*="command-"]');
        $cell.off('click.bootgridCommands');
        if (actions.length > 0) {
            $cell.on(
                'click.bootgridCommands',
                '[class*="command-"]',
                this.cellCommandHandler
            );
            actions.each((i, el) => {
                let command = el.className.match(/command-([^\s]+)/)?.[1];
                if (command) {
                    this._linkCellCommand($(el), command, cell);
                }
            })
        }
    }

    _onCellCommand(event) {
        const command = event.currentTarget.className.match(/command-([^\s]+)/)?.[1];
        const cmdobj = this._getCommands()[command] ?? null;
        if (!cmdobj?.method) {
            return;
        }

        for (const requirement of cmdobj.requires ?? []) {
            if (!(requirement in this.crud)) {
                return;
            }
        }

        const cell = $(event.delegateTarget).data('bootgrid-cell');
        if (cell) {
            event.stopPropagation();
            cmdobj.method.call(event.currentTarget, event, cell);
        }
    }

    _linkCellCommand($selector, command, cell) {
        const commands = this._getCommands();
        if (command in commands) {
            if (!commands[command]?.method && !commands[command]?.onRendered) {
                return;
            }

            commands[command].onRendered?.bind($selector)(cell);
        }
    }

    _linkFooterCommands(commands) {
        Object.keys(commands).map((k) => {
            if (!commands[k]?.method && !commands[k]?.onRendered) {
                return;
            }

            let has_option = true;
            for (let i = 0; i < commands[k]['requires'].length; i++) {
                if (!(commands[k]['requires'][i] in this.crud)) {
                    has_option = false;
                }
            }

            const $command = this.$element.find(".command-" + k);
            const exists = $command.length > 0;

            if (has_option && exists) {
                $command.unbind('click').on("click", function (event) {
                    event.stopPropagation();
                    commands[k].method?.bind(this)(event);
                });
            } else if (exists) {
                console.log(`not all requirements met to link ${k} for table ${this.id}`);
            }

            if (exists) {
                commands[k].onRendered?.bind($command)();
            }
        });
    }

    /**
     * @param {*} searchVal String to search for
     * @param {*} e Event that triggered the search, usually an input field keyup
     */
    _search(searchVal, e) {
        e.stopPropagation();
        if (this.searchPhrase !== searchVal || (e.which === 13 && searchVal !== "")) {
            this.searchPhrase = searchVal;
            if (e.which === 13 || searchVal.length === 0 || searchVal.length >= 1) {
                if (this.options.ajax) {
                    window.clearTimeout(this.searchTimer);
                    this.searchTimer = window.setTimeout(() => {
                        this._reload();
                    }, this.options.searchSettings.delay);
                } else {
                    this.table.setFilter((data, filterParams) => {
                        return Object.values(data).some(
                            val => typeof val === 'string' && val.toLowerCase().includes(this.searchPhrase.toLowerCase())
                        )
                    });
                }
            }
        } else if (searchVal === "" && !this.options.ajax) {
            this.table.clearFilter();
        }
    }

    _updateSearchClear() {
        $(`#${this.id}-search-clear`).toggle($(`#${this.id}-search-field`).val() !== "");
    }

    _showMaximized() {
        if (this.$maximizeModal) {
            this.$maximizeModal.modal('hide');
            return;
        }

        const $header = $(`#${this.id}-header`);
        const $table = this.$element;
        const $placeholder = $('<span>').insertBefore($header);
        const $modal = $('<div class="modal fade bootgrid-maximize-modal" role="dialog">');
        const $maximizeBtn = $(`#${this.id}-maximize`);
        $modal.append(`
            <div class="modal-backdrop fade in"></div>
            <div class="modal-dialog">
                <div class="modal-content">
                    <div class="modal-body"></div>
                </div>
            </div>
        `);

        $modal.find('.modal-content').css({
            'margin-top': $("header.page-head").outerHeight(),
            'margin-bottom': 0,
            'margin-left': 0,
            'margin-right': 0,
            'height': $("#navigation").outerHeight() ||
                // Mobile navigation collapses below 768px and reports 0 height.
                window.innerHeight - $("header.page-head").outerHeight()
        });

        /* ensure model is "stacked" properly to allow the next dialog to overlay it */
        $(`#${this.id}`).after($modal);

        this.$maximizeModal = $modal;
        $modal.find('.modal-body').append($header, $table);
        $maximizeBtn.attr({
            title: this.translations.minimizeGrid,
            'aria-label': this.translations.minimizeGrid
        }).find('.icon').removeClass('fa-expand').addClass('fa-xmark');

        $modal.one('shown.bs.modal', () => {
            this.table.setHeight(false);
            $table.css({height: '', minHeight: '', maxHeight: ''});
            $table.find('.tabulator-tableholder').css({height: '', maxHeight: ''});
            this.table.redraw(true);
        });

        $modal.one('hidden.bs.modal', () => {
            $placeholder.after($header, $table).remove();
            $maximizeBtn.attr({
                title: this.translations.maximizeGrid,
                'aria-label': this.translations.maximizeGrid
            }).find('.icon').removeClass('fa-xmark').addClass('fa-expand');
            this.$maximizeModal.remove();
            this.$maximizeModal = null;
            this._onDimensionChange();
            this.table.redraw(true);
        });

        $modal.modal({ backdrop: 'static', keyboard: false });
    }

    _renderActionBar() {
        if (!this.options.navigation) {
            return;
        }

        this.$element.before($(this._getHeader()));

        // column selection dropdown search bar
        const $menu = $(`#${this.id}-columnselect-items`);
        $menu.on("input", ".columnsearch", function () {
            var q = $.trim($(this).val()).toLowerCase();

            $menu.children("li").not(".columnsearch-li, .divider").each(function () {
                var text = $(this).text().trim().toLowerCase();
                $(this).toggle(text.indexOf(q) !== -1);
            });
        });

        // search functionality
        $(`#${this.id}-search-field`).val(this.searchPhrase).on("keyup", (e) => {
            this._search($(`#${this.id}-search-field`).val(), e);
        }).on("input", () => this._updateSearchClear());
        this._updateSearchClear();

        $(`#${this.id}-search-clear`).on("click", (e) => {
            $(e.currentTarget).tooltip('hide');
            $(`#${this.id}-search-field`).val("").trigger("keyup").focus();
            this._updateSearchClear();
        });

        // Refresh
        if (this.options.ajax) {
            $(`#${this.id}-refresh-button`).click(() => {
                // XXX This refreshes the data, but doesn't trigger a loading screen
                this._reload();
            });
        } else {
            $(`#${this.id}-refresh-button`).remove();
        }

        // Rowcount
        this.curRowCount = localStorage.getItem(`${this.persistenceID}-rowCount`) || this.options.rowCount[0];
        if (/^\+?(0|[1-9]\d*)$/.test(this.curRowCount)) {
            this.curRowCount = parseInt(this.curRowCount);
        } else {
            this.curRowCount = true;
        }
        $(`#${this.id}-rowcount-text`).text(this.curRowCount === true ? this._translate('all') : this.curRowCount);

        this.options.rowCount.forEach((count) => {
            let item = $(`
                <li data-action="${count}"
                    class="${count.toString() === this.curRowCount.toString() ? 'active' : ''}"
                    aria-selected="${count.toString() === this.curRowCount.toString() ? 'true' : 'false'}">
                    <a>${count === true ? this._translate('all') : count}</a>
                </li>
            `).on('click', (e) => {
                e.preventDefault();

                let target = $(e.currentTarget);
                let newRowCount = target.data('action');

                if (newRowCount !== this.curRowCount) {
                    this.curRowCount = newRowCount;
                    if (!this.options.ajax) {
                        this.table.curRowCount = this.curRowCount;
                    }
                    localStorage.setItem(`${this.persistenceID}-rowCount`, this.curRowCount);
                    this._setPersistence(true);
                    this.table.setPageSize(newRowCount);

                    $(`#${this.id}-rowcount-text`).text(newRowCount === true ? this._translate('all') : newRowCount);

                    $.each($(`#${this.id}-rowcount-items li`), (i, value) => {
                        let $li = $(value);
                        let thisRowCount = $li.data('action');
                        thisRowCount.toString() === this.curRowCount.toString() ?
                            $li.addClass("active") && $li.attr('aria-selected', 'true') :
                            $li.removeClass("active") && $li.attr('aria-selected', 'false')
                    });
                }

            });
            $(`#${this.id}-rowcount-items`).append(item);
        });

        // Column selection handled after data load (see registerEvents)

        // Reset button
        if (this.options.resetButton) {
            let $resetBtn = $(`
                <button id="${this.id}-reset" class="btn btn-default" type="button" data-toggle="tooltip"
                        title="${this.translations.resetGrid}">
                    <span class="icon fa-solid fa-share-square"></span>
                </button>
            `).on('click', (e) => {
                e.stopPropagation();
                if (!this.persistence) {
                    return;
                }
                Object.keys(localStorage)
                    .filter(key => key.startsWith(`tabulator-${this.persistenceID}`) || key.startsWith(this.persistenceID))
                    .forEach(key => localStorage.removeItem(key));
                this._setPersistence(false);
                location.reload();
            });

            $(`#${this.id}-actions-group`).append($resetBtn);
        }

        // Maximize grid button
        const $maximizeBtn = $(`
            <button id="${this.id}-maximize" class="btn btn-default" type="button" data-toggle="tooltip"
                    title="${this.translations.maximizeGrid}" aria-label="${this.translations.maximizeGrid}">
                <span class="icon fa-solid fa-expand"></span>
            </button>
        `).on('click', () => {
            this._showMaximized();
        });

        $(`#${this.id}-actions-group`).append($maximizeBtn);
    }

    _renderFooterCommands() {
        const $footerPrimary = $(`#${this.id} > .tabulator-footer > .tabulator-footer-contents > .tabulator-paginator`);
        const $footerSecondary = $(`#${this.id} > .tabulator-footer > .tabulator-footer-contents`);
        let $commandContainer = $('<div class="text-left bootgrid-footer-commands">');

        // select only footer commands that pass the filter (and crud uri requirements) and sort by sequence
        const commands = Object.fromEntries(
            Object.entries(this._getCommands())
                .filter(([_, v]) => !v?.requires || v.requires.every(key => key in this.crud))
                .filter(([_, v]) => v?.footer && (typeof v.filter !== "function" || v.filter()))
                .sort(([, a], [, b]) => a.sequence - b.sequence)
        );

        for (const [key, command] of Object.entries(commands)) {
            if (key === 'add' && !this.addButton) {
                // special case: not included in the template so don't render it
                continue;
            }

            if (key === 'delete-selected' && !this.deleteSelectedButton) {
                continue;
            }

            const title = typeof command?.title === "function"
                ? command.title() : command?.title;

            const classname = typeof command?.classname === "function"
                ? command.classname() : command?.classname;

            const $element = $("<button>", {
                type: "button",
                title: title ?? "",
                class: `btn btn-xs ${key === "add" ? "btn-primary" : "btn-default"} command-${key} bootgrid-tooltip`
            }).append($("<span>").addClass(classname ?? ""));

            if (command?.primary) {
                $commandContainer.append($element);
            } else {
                $element.appendTo($footerSecondary);
            }
        }

        $footerPrimary.after($commandContainer);

        // if there are custom commands defined, inject them here
        if (this.customCommands !== null) {
            this.customCommands.appendTo($footerSecondary);
        }

        // bind tooltips
        $(`#${this.id} > .tabulator-footer`).find('.bootgrid-tooltip').each((i, el) => {
            $(el).tooltip({container: 'body', trigger: 'hover'});
        });

        this._linkFooterCommands(commands);
    }

    _populateColumnSelection() {
        let columns = this.table.getColumns();
        for (let column of columns) {
            let definition = column.getDefinition();

            if (definition?.formatter === "rowSelection" || !definition.selectable) {
                continue;
            }

            let item = $(`
                <li>
                    <label class="dropdown-item">
                        <input class="dropdown-item-checkbox ${this.id}-columnselect-input" name="${definition.field}" type="checkbox" value="1" ${column.isVisible() ? 'checked="checked"' : ''}/>
                        ${definition.title || definition.field || "&nbsp;"}
                    </label>
                </li>
            `).on('change', (e) => {
                e.stopPropagation();
                let $target = $(e.currentTarget);
                let $checkbox = $target.find('input');
                // keep open on label click
                $(`#${this.id}-columnselect-container`).addClass('open');

                column.toggle();

                // make sure to redraw the table so new column widths are calculated
                this.table.redraw(true);
                this._onDataProcessed();
            })

            $(`#${this.id}-columnselect-items`).append(item);
        }
    }

    /**
    * backwards compatible UIBootgrid actionbar
    */
    _getHeader() {
        return `
            <div id="${this.id}-header" class="bootgrid-header container-fluid">
                <div class="row">
                    <div class="col-sm-12 actionBar">
                        <div class="search form-group">
                            <div class="input-group">
                                <span class="icon fa-solid input-group-addon fa-magnifying-glass"></span>
                                <input id="${this.id}-search-field" type="text" class="search-field form-control" placeholder="${this._translate('search')}">
                                <button id="${this.id}-search-clear" class="search-clear" type="button" data-toggle="tooltip"
                                        title="${this._translate('clearSearch')}" aria-label="${this._translate('clearSearch')}">
                                    <span class="fa-solid fa-xmark"></span>
                                </button>
                            </div>
                        </div>
                        <div id="${this.id}-actions-group" class="actions btn-group">
                            <button id="${this.id}-refresh-button" class="btn btn-default" type="button" title="${this._translate('refresh')}">
                                <span class="icon fa-solid fa-arrows-rotate"></span>
                            </button>
                            <div id="${this.id}-rowcount-container" class="dropdown btn-group">
                                <button id="${this.id}-rowcount-button" class="btn btn-default dropdown-toggle" type="button" data-toggle="dropdown" aria-expanded="false">
                                    <span id="${this.id}-rowcount-text" class="dropdown-text"></span>
                                    <span class="caret"></span>
                                </button>
                                <ul id="${this.id}-rowcount-items" class="dropdown-menu pull-right" role="menu"></ul>
                            </div>
                            <div id="${this.id}-columnselect-container" class="dropdown btn-group">
                                <button id="${this.id}-columnselect-button" class="btn btn-default dropdown-toggle" type="button" data-toggle="dropdown" aria-expanded="false">
                                    <span class="dropdown-text"><span class="icon fa-solid fa-list"></span></span>
                                    <span class="caret"></span>
                                </button>
                                <ul id="${this.id}-columnselect-items" class="dropdown-menu pull-right" role="menu">
                                    <li class="dropdown-search columnsearch-li">
                                        <input type="text" class="form-control input-sm columnsearch" placeholder="${this._translate('searchColumns')}"/>
                                    </li>
                                    <li class="divider"></li>
                                </ul>
                            </div>
                        </div>
                    </div>
                </div>
            </div>
        `
    }

    /**
     * Expand a specific group in a Tabulator table once after data reload.
     * Intended for use after adding/copying a row, based on the selected option
     * in a <select> element inside a dialog.
     *
     * @param {string} dialogId - ID (without '#') of the dialog that contains the groupBy field
     */
    expandGroupBy(dialogId) {
        if (!this.table?.options?.groupBy) return;

        const $dialogElement = $(`#${dialogId}`);
        if (!$dialogElement.length) return;

        // Since we groupBy e.g. %interface instead of interface, we need to adjust the field name to match.
        // We also only match the first level inside a groupBy array, as children will not be rendered
        // until their parent is expanded, thus making them impossible to target recursively
        const rawGroupBy = this.table.options.groupBy;
        const firstGroupField = Array.isArray(rawGroupBy) ? rawGroupBy[0] : rawGroupBy;
        const groupFieldName = String(firstGroupField || '').replace(/^%/, '');
        const $selectElement = $dialogElement.find(
            `select[id$=".${groupFieldName}"], select[id="${groupFieldName}"]`
        );
        if (!$selectElement.length) return;

        const selectedGroupKey = $selectElement.find('option:selected').text().trim();

        const expandOnceAfterReload = () => {
            this.table.off('dataProcessed', expandOnceAfterReload);
            const groupToExpand = this.table.getGroups(true).find(group =>
                String(group.getKey()).trim().toLowerCase() === selectedGroupKey.toLowerCase()
            );
            if (groupToExpand) {
                groupToExpand.show();
            }
        };

        this.table.on('dataProcessed', expandOnceAfterReload);
    }

    /**
     * Expand top level dataTree rows whose immediate child count increased.
     *
     * In tree view, category labels are not unique and the new/updated row
     * could appear under any matching label or even create a new top-level node.
     * Tracking by row index before/after reload ensures only the actual
     * parent row(s) whose child count grew are expanded, avoiding expanding
     * all rows with the same label.
     */
    expandDataTree() {
        if (!this.table?.options?.dataTree) return;

        const snapshot = () => {
            const rowMap = new Map();
            (this.table.getRows() || []).forEach(row => {
                rowMap.set(row.getIndex(), (row.getTreeChildren() || []).length);
            });
            return rowMap;
        };

        const beforeSnapshot = snapshot();

        const expandOnceAfterReload = () => {
            this.table.off('dataProcessed', expandOnceAfterReload);
            const afterSnapshot = snapshot();
            afterSnapshot.forEach((childCount, rowId) => {
                if (childCount > (beforeSnapshot.get(rowId) ?? 0)) {
                    this.table.getRow(rowId).treeExpand();
                }
            });
        };

        this.table.on('dataProcessed', expandOnceAfterReload);
    }

    tabulatorDefaults() {
        return {
            debugInvalidOptions:false,
            autoResize: false,
            index: this.options.datakey,
            renderVertical:"basic",
            persistence: {
                sort: true,
                filter: false,
                headerFilter: true,
                group: true,
                page: false,
                columns: true,
            },
            persistenceMode: "local",
            persistenceWriterFunc: debounce(function(id, type, data) {
                if (type === 'columns') {
                    data = data.map((col) => {
                        if (!col.userDefinedWidth) delete col.width;
                        return col;
                    });
                }

                localStorage.setItem(`${id}-${type}`, JSON.stringify(data));
            }),
            movableColumns: true,
            persistenceID:this.persistenceID,
            selectableRows: false,
            selectableRowsPersistence: false,
            rowHeader: { // implements row selection checkbox
                formatter:"rowSelection",
                width: "20",
                titleFormatter: "rowSelection",
                headerSort: false,
                resizable: false,
                frozen: true,
                headerHozAlign: "center",
                hozAlign: "center",
            },
            rowFormatter: (row) => {
                // mute a row if said row is disabled (enabled=false or disabled=true)
                let data = row.getData();

                if (('disabled' in data && data.disabled == "1") || ('enabled' in data && data.enabled == "0")) {
                    $(row.getElement()).addClass('text-muted');
                }
            },
            // Start a group open if it was remembered. Open any group with an empty header (wins over persistence).
            groupStartOpen: (value, count, data, group) => {
                const isEmptyLabel = value == null || String(value).trim() === '';
                return isEmptyLabel ? true : this.rememberedGroupKeys.has(group.getKey());
            },
            height: 120, /* represents the "no results found" view */
            resizable: "header",
            placeholder: this.placeholder[0],
            layout: 'fitColumns',
            // tabulator uses "." for nested field access, disable this behavior since our keys can contain a dot.
            nestedFieldSeparator:false,
            columns: this._parseColumns(),

            /* SERVER-SIDE OPTIONS */
            dataLoaderLoading: '<span style="height: 33px;"></span>',

            /* Pagination labels follow the selected OPNsense interface language. */
            locale: 'opnsense',
            langs: {'opnsense': {pagination: {
                first_title: this.translations.firstPage || 'First Page',
                prev_title: this.translations.prevPage || 'Prev Page',
                next_title: this.translations.nextPage || 'Next Page',
                last_title: this.translations.lastPage || 'Last Page',
                page_title: this.translations.showPage || 'Show Page'
            }}},
            /* pagination */
            pagination: true,
            paginationOutOfRange: function(curPage, maxPage) {
                return 'first';
            },
            paginationCounter: (pageSize, currentRow, currentPage, totalRows, totalPages) => {
                let end, start;

                if (this.options.ajax) {
                    totalRows = this.paginationTotal;
                    pageSize = this.curRowCount === true ? this.paginationTotal : this.curRowCount;
                }

                end = currentPage * pageSize;
                start = (totalRows === 0) ? 0 : ((currentPage - 1) * pageSize) + 1;
                end = (totalRows === 0 || end === -1 || end > totalRows) ? totalRows : end;

                if (!this.options.navigation) {
                    return '';
                }
                if (this.totalKnown || !this.options.ajax) {
                    return this._translate('infosTotal', {start: start, end: end, totalRows: totalRows});
                } else {
                    return this._translate('infos', {start: start, end: end});
                }
            },
            paginationMode: "remote",
            dataSendParams: { // map tabulator keywords to our backend
                'page': 'current',
                'size': 'rowCount',
                'sorters': 'sort',
            },
            dataReceiveParams: { // map tabulator keywords to our backend
                'data': 'rows'
            },
            ajaxResponse: (url, params, response) => {
                this.loading = false;
                $(`#${this.id} > .tabulator-tableholder > .bootgrid-overlay`).remove();

                // handle pagination response, set last_page as appropriate
                // the counter text (showing x of y) is handled in the 'paginationCounter'
                if (response.total_rows != undefined) {
                    // we don't know the 'last_page'
                    if (response.rowCount == params.rowCount) {
                        response['last_page'] = response.current + 1;
                    } else {
                        // we've stumbled on the last page
                        response['last_page'] = response.current;
                    }
                    this.paginationTotal = response.total_rows;
                    this.totalKnown = false;
                } else {
                    // total is known
                    let last_page = params.rowCount < 0 ? 1 : Math.ceil(response.total / params.rowCount);
                    response['last_page'] = last_page;
                    this.paginationTotal = response.total;
                    this.totalKnown = true;
                }

                return response;
            },

            /* server-side filtering/search logic */
            filterMode: "remote",
            ajaxRequestFunc: (url, config, params) => {
                this.loading = true;
                $(`#${this.id} > .tabulator-tableholder`)
                    .prepend($('<span class="bootgrid-overlay"><i class="fa fa-spinner fa-spin"></i></span>'));

                // params.filter is an array of filter objects:
                // [
                //     {field:"age", type:">", value:52}, //filter by age greater than 52
                //     {field:"height", type:"<", value:142}, //and by height less than 142
                // ]
                // This is currently unused, as our searchPhrase requires a different format
                // on the backend.

                if (this.searchPhrase !== "") {
                    params['searchPhrase'] = this.searchPhrase;
                }

                if (params?.sort ?? false) {
                    // map tabulator sort mechanism
                    let sort = {};
                    params.sort.forEach((s) => {
                        sort[s.field] = s.dir;
                    });

                    params.sort = sort;
                }

                // handle rowCount
                params['rowCount'] = this.curRowCount === true ? -1 : this.curRowCount;

                delete params.filter;

                params = this.options.requestHandler(params);

                return new Promise((resolve, reject) => {
                    config = {
                        ...this.options.ajaxConfig,
                        url: url,
                        data: JSON.stringify(params),
                        success: (response) => {
                            if (typeof (response) === "string") {
                                response = $.parseJSON(response);
                            }

                            response = this.options.responseHandler(response);
                            resolve(response);
                        },
                        error: (jqXHR, textStatus, errorThrown) => {
                            reject();
                        }
                    }

                    $.ajax(config);
                });
            },

            /* server-side sorting logic (see ajaxRequestFunc()) */
            sortMode: "remote",
            headerSortElement: (column, dir) => {
                switch (dir) {
                    case "asc":
                    case "desc":
                        return '<div class="tabulator-arrow"></div>';
                        break;
                    default:
                        return "";
                        break;
                }
            }
        };
    }

    /**
     * set current page and scroll to row
     * @param {*} id dataIdentifier option value
     */
    setPageByRowId(id) {
        let page = typeof(this.curRowCount !== "boolean") ? parseInt((id / this.curRowCount) + 1) : 1;

        this.searchPhrase = "";
        $(`#${this.id}-search-field`).val("");
        this._updateSearchClear();
        this.table.setPage(page).then(() => {
            this.table.scrollToRow(id).then(() => {
                const $el = $(this.table.getRow(id).getElement());
                $el.addClass('highlight-bg');
                setTimeout(() => $el.removeClass('highlight-bg'), 800);
            })
        });
    }

    /**
     * @param {boolean} inplace keep current page selection and maintain scroll position
     */
    _reload(inplace=false) {
        let page = this.table.getPage();

        const scrollPos = this.scrollPos;

        // both calls trigger an ajax request
        if (inplace) {
            this.table.setPage(page).then(() => this._maintainScrollPosition(scrollPos));
        } else {
            this.table.replaceData();
        }
    }

    /**
     * Set up async data sources as configured, but do some validation as well.
     */
    _initializeAsyncDataSources() {
        const claimedColumns = new Set();

        for (const [name, config] of Object.entries(this.options.asyncDataSources)) {
            // A source named after its only column does not need an explicit columns list.
            const columns = config.columns ?? [name];
            if ((!config.url && !config.request) || !Array.isArray(columns) || columns.length === 0) {
                console.error(`Invalid async data source '${name}'`);
                continue;
            }

            const invalidColumn = columns.find(column => !(column in this.gridView) || claimedColumns.has(column));
            if (invalidColumn) {
                console.error(`Invalid or duplicate async column '${invalidColumn}' in source '${name}'`);
                continue;
            }

            columns.forEach(column => {
                claimedColumns.add(column);
                // Remote sorting cannot be correct for fields absent from the primary data source.
                this.gridView[column].sortable = false;
            });
            this.asyncDataSources.set(name, {
                config,
                columns: columns,
                active: config.active ?? true,
                refresh: config.refresh ?? true,
                resolved: false,
                loading: false,
                generation: 0,
                pendingKeys: null,
                cache: new Map()
            });
            columns.forEach(column => this.asyncDataColumns.set(column, this.asyncDataSources.get(name)));
        }
    }

    /**
     * get data of a cell, short-circuit to cell.getData() for any normal
     * cell, but if it's part of an async column, apply either
     * resolved, missing or pending based on internal cache state.
     */
    _asyncFormatterData(cell) {
        const data = cell.getData();
        const source = this.asyncDataColumns.get(cell.getColumn().getField());
        if (!source?.active) {
            return data;
        }

        const key = String(data[this.options.datakey]);
        const isPending = source.loading &&
            (source.pendingKeys === null || source.pendingKeys.has(key));
        let patch = isPending ? source.config.pending : source.cache.get(key);
        if (!isPending && !source.cache.has(key)) {
            patch = source.resolved ? source.config.missing : source.config.pending;
        }
        if (source.columns.length === 1) {
            patch = {[source.columns[0]]: patch};
        }

        const overlay = {};
        source.columns.forEach(column => {
            if (patch && Object.prototype.hasOwnProperty.call(patch, column)) {
                overlay[column] = patch[column];
            }
        });
        return {...data, ...overlay};
    }

    /**
     * Format the header of an async data column and add a refresh button when enabled.
     */
    _asyncHeaderFormatter(source, formatter, label) {
        return (cell, formatterParams, onRendered) => {
            const content = formatter ?
                formatter(cell, formatterParams, onRendered) :
                document.createTextNode(label);
            const element = $('<span>').append(content);
            if (!source.refresh) {
                return element[0];
            }

            const refresh = $('<span>', {
                class: 'async-data-refresh',
                'data-toggle': 'tooltip',
                title: this._translate('refresh')
            }).css({cursor: 'pointer', marginLeft: '4px'})
                .append($('<i>', {class: 'fa-solid fa-fw fa-rotate-right'}))
                .on('click', (event) => {
                    event.stopPropagation();
                    if (source.active) {
                        this._fetchAsyncDataSource(source, true);
                    }
                });

            return element.append(refresh)[0];
        };
    }

    /**
     * auxiliary data is rendered via the formatters (_asyncFormatterData) to prevent having to
     * call .update() directly on the whole table.
     */
    _redrawAsyncDataSource(source) {
        const rows = new Set();
        source.columns.forEach(column => {
            this.table.getColumn(column)?.getCells().forEach(cell => rows.add(cell.getRow()));
        });

        // Reformat instantiated rows, including the virtual DOM buffer. Rows which
        // have not been instantiated resolve the aux data cache when first rendered.
        rows.forEach(row => row.reformat());
    }

    /**
     * Handle auxiliary data fetch
     */
    async _fetchAsyncDataSource(source, refresh=false) {
        const rows = source.config.loadMissing ? this.table.getData().filter(row => {
            const key = row[this.options.datakey];
            return key !== undefined && key !== null && (refresh || !source.cache.has(String(key)));
        }) : this.table.getData();
        if (source.config.loadMissing && rows.length === 0) {
            source.resolved = true;
            return;
        }

        const generation = ++source.generation;
        source.loading = true;
        source.pendingKeys = source.config.loadMissing ?
            new Set(rows.map(row => String(row[this.options.datakey]))) : null;
        this._redrawAsyncDataSource(source);

        let failed = false;
        let values;
        try {
            if (refresh) {
                await source.config.refreshHandler?.();
            }
            const response = source.config.request ?
                await source.config.request(rows, refresh) :
                await $.ajax({
                    method: 'GET',
                    dataType: 'json',
                    ...source.config.ajaxConfig,
                    url: source.config.url
                });
            values = source.config.responseHandler ? source.config.responseHandler(response) : response;
        } catch {
            failed = true;
        }

        if (generation !== source.generation) {
            return;
        }

        if (!failed) {
            if (source.config.loadMissing) {
                Object.entries(values ?? {}).forEach(([key, value]) => source.cache.set(key, value));
                rows.forEach(row => {
                    const key = String(row[this.options.datakey]);
                    if (!source.cache.has(key)) {
                        source.cache.set(key, source.columns.length === 1 ? source.config.missing : undefined);
                    }
                });
            } else {
                source.cache = new Map(Object.entries(values ?? {}));
            }
        }

        // Keep a previous successful result on failure, but don't leave an initial request pending forever.
        source.resolved = true;
        source.loading = false;
        source.pendingKeys = null;
        this._redrawAsyncDataSource(source);
        if (!failed && source.config.loadMissing) {
            this._loadAsyncDataSources();
        }
    }

    /**
     * Entry point for auxiliary data called on dataProcessed to make sure we don't hold up rendering of the grid.
     */
    _loadAsyncDataSources() {
        this.asyncDataSources.forEach(source => {
            const hasMissingRows = source.config.loadMissing && this.table.getData().some(row => {
                const key = row[this.options.datakey];
                return key !== undefined && key !== null && !source.cache.has(String(key));
            });
            if (source.active && !source.loading && (!source.resolved || hasMissingRows)) {
                this._fetchAsyncDataSource(source);
            }
        });
    }

    _maintainScrollPosition(pos) {
        $(`#${this.id} > .tabulator-tableholder`)[0].scrollTop = pos;
    }

    _getPlaceholder() {
        return $(`#${this.id}-placeholder`);
    }

    /**
    *  register commands
    *
    * The command object can have the following properties:
    * - method: a function that is executed on command click. function signature is (event, cell).
    *           the cell object is apssed in only if footer: false
    * - title: translated title to be shown as a tooltip. Can be a function with the cell object as param
    * - requires: an array of strings marking which this.crud properties are required
    * - sequence: order of commands rendering
    * - footer: true|false whether this command should be rendered in the table footer
    * - primary: true|false only if footer: true, whether this command should be rendered as part
    *            of the primary button container (intended for primary CRUD actions)
    * - classname: required. icon class added to the span inside the button element. Can be a function with
    *               the cell object as param
    * - filter: a function that returns true or false determining if the command should be rendered.
    *           the cell object is passed in only if footer: false
    * - onRendered: a function that runs after the element including event bindings have been rendered,
    *               this allows the caller to override the behavior. The element is bound to the
    *               function, but the full cell object is passed in as a parameter as well (but only if footer: false).
    *               This function has priority over 'method'.
    */
    _getCommands() {
        let result = {
            "add": {
                method: this.command_add.bind(this),
                requires: ['get', 'set'],
                classname: 'fa fa-plus fa-fw',
                sequence: 100,
                footer: true,
                primary: true,
                title: this._translate('add')
            },
            "edit": {
                method: this.command_edit.bind(this),
                classname: 'fa fa-fw fa-pencil',
                requires: ['get', 'set'],
                sequence: 100,
                title: this._translate('edit')
            },
            "delete": {
                method: this.command_delete.bind(this),
                classname: 'fa fa-fw fa-trash-o',
                requires: ['del'],
                sequence: 500,
                title: this._translate('delete')
            },
            "copy": {
                method: this.command_copy.bind(this),
                classname: 'fa fa-fw fa-clone',
                requires: ['get', 'set'],
                sequence: 200,
                title: this._translate('clone')
            },
            "info": {
                method: this.command_info.bind(this),
                classname: 'fa fa-fw fa-info-circle',
                requires: ['info'],
                sequence: 500,
                title: this._translate('info')
            },
            "toggle": {
                method: this.command_toggle.bind(this),
                requires: ['toggle'],
                sequence: 100,
                title: (cell) => {
                    if (parseInt(cell.getValue()) === 1) {
                        return this._translate('disable');
                    } else {
                        return this._translate('enable');
                    }
                }
            },
            "enable-selected": {
                method: this.command_toggle_selected.bind(this, true),
                requires: ['toggle'],
                classname: 'fa fa-fw fa-check-square-o',
                sequence: 200,
                filter: () => {
                    return this.options.selection && this.options.multiSelect && !this.options.stickySelect;
                },
                footer: true,
                primary: true,
                title: this._translate('enableSelected'),
            },
            "disable-selected": {
                method: this.command_toggle_selected.bind(this, false),
                requires: ['toggle'],
                classname: 'fa fa-fw fa-square-o',
                sequence: 300,
                filter: () => {
                    return this.options.selection && this.options.multiSelect && !this.options.stickySelect;
                },
                footer: true,
                primary: true,
                title: this._translate('disableSelected'),
            },
            "delete-selected": {
                method: this.command_delete_selected.bind(this),
                requires: ['del'],
                classname: 'fa fa-trash-o fa-fw',
                sequence: 400,
                filter: () => {
                    return this.options.selection;
                },
                footer: true,
                primary: true,
                title: this._translate('deleteSelected')
            }
        };

        // register additional commands
        $.each(this.options.commands, (k, v) => {
            result[k] ??= { requires: [], sequence: 1 };
            Object.assign(result[k], v);
        });
        return result;
    }

    /**
     * Return the generic formatters available to every template. If a template
     * overrides one of these formatters by providing their own function, the compatibility
     * layer will already have converted the function signature
     */
    _internalFormatters() {
        return {
            default: (cell, formatterParams, onRendered) => {
                /**
                 * default formatter: called for every cell where no formatter is explicitly defined.
                 * No sanitization is performed
                 */
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                const key = `%${cell.getColumn().getDefinition().field}`;
                const data = this._asyncFormatterData(cell);
                return data[key] ?? data[cell.getField()] ?? cell.getValue();
            },
            commands: (cell, formatterParams, onRendered) => {
                let html = [];
                let commandlist = Object.entries(this._getCommands())
                    .filter(([_, c]) => !c?.footer && (typeof c.filter !== "function" || c.filter(cell)))
                    .map(([name, c]) => ({ ...c, name }))
                    .sort((a, b) => a.sequence - b.sequence);

                let rowid = this.options.datakey;

                commandlist.map((command) => {
                    let has_option = command.classname !== undefined;

                    for (let i = 0; i < command.requires.length; i++) {
                        if (!(command.requires[i] in this.crud)) {
                            has_option = false;
                        }
                    }

                    if (has_option) {
                        const title = typeof command?.title === "function" ? "" : command?.title;

                        const classname = typeof command.classname === "function"
                            ? command.classname(cell) : command.classname;

                        const $button = $("<button>", {
                            type: "button",
                            title: title ?? "",
                            class: `btn btn-xs btn-default bootgrid-tooltip command-${command.name}`
                        }).attr("data-row-id", cell.getData()[rowid]).append($("<span>").addClass(classname));

                        html.push($button[0].outerHTML);
                    }
                });

                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                return html.join('\n');
            },
            commandsWithInfo: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                return '<button type="button" class="btn btn-xs btn-default command-info bootgrid-tooltip" data-row-id="' + cell.getData()[this.options.datakey] + '"><span class="fa fa-fw fa-info-circle"></span></button> ' +
                    '<button type="button" class="btn btn-xs btn-default command-edit bootgrid-tooltip" data-row-id="' + cell.getData()[this.options.datakey] + '"><span class="fa fa-fw fa-pencil"></span></button>' +
                    '<button type="button" class="btn btn-xs btn-default command-copy bootgrid-tooltip" data-row-id="' + cell.getData()[this.options.datakey] + '"><span class="fa fa-fw fa-clone"></span></button>' +
                    '<button type="button" class="btn btn-xs btn-default command-delete bootgrid-tooltip" data-row-id="' + cell.getData()[this.options.datakey] + '"><span class="fa fa-fw fa-trash-o"></span></button>';
            },
            rowtoggle: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                if (parseInt(cell.getValue(), 2) === 1) {
                    return '<span style="cursor: pointer;" class="fa fa-fw fa-check-square-o command-toggle bootgrid-tooltip" data-value="1" data-row-id="' + cell.getData()[this.options.datakey] + '"></span>';
                } else {
                    return '<span style="cursor: pointer;" class="fa fa-fw fa-square-o command-toggle bootgrid-tooltip" data-value="0" data-row-id="' + cell.getData()[this.options.datakey] + '"></span>';
                }
            },
            boolean: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                if (parseInt(cell.getValue(), 2) === 1) {
                    return "<span class=\"fa fa-fw fa-check\" data-value=\"1\" data-row-id=\"" + cell.getData()[this.options.datakey] + "\"></span>";
                } else {
                    return "<span class=\"fa fa-fw fa-times\" data-value=\"0\" data-row-id=\"" + cell.getData()[this.options.datakey] + "\"></span>";
                }
            },
            bytes: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                if (cell.getValue() && cell.getValue() > 0) {
                    return byteFormat(cell.getValue(), 2);
                }
                return '';
            },
            statusled: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                if (cell.getValue() && cell.getValue() == 'red') {
                    return "<span class=\"fa fa-fw fa-square text-danger\"></span>";
                } else if (cell.getValue() && cell.getValue() == 'green') {
                    return "<span class=\"fa fa-fw fa-square text-success\"></span>";
                } else {
                    return "<span class=\"fa fa-fw fa-square text-muted\"></span>";
                }
            },
            datetime: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });

                return cell.getValue() ? moment(parseInt(cell.getValue())*1000).format("lll") : "";
            },
            isodatetime: (cell, formatterParams, onRendered) => {
                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                });
                if (cell.getValue()) {
                    return moment((new Date(cell.getValue())).getTime()).format("lll");
                } else {
                    return "";
                }
            },
            expand: (cell, formatterParams, onRendered) => {
                const key = `%${cell.getColumn().getDefinition().field}`;
                const data = cell.getData();
                const val = data[key] ?? cell.getValue();

                if (!val) return "";

                const isValid =
                    typeof val === "string" ||
                    (Array.isArray(val) && val.every(v => typeof v === "string"));

                if (!isValid) {
                    console.warn(`"expand" formatter encountered invalid data for column '${cell.getField()}'`);
                    return "";
                }

                const maxLines = 10;
                const lines = typeof val === "string" ? val.split(",").map(s => s.trim()).filter(Boolean) : val;

                if (lines.length <= maxLines) {
                    return $('<div/>')
                        .css("white-space", "pre-wrap")
                        .text(lines.join("\n"))[0];
                }

                const preview = lines.slice(0, maxLines).join("\n") + "\n…";
                const stateKey = "_expandCollapsed";
                if (cell[stateKey] == null) cell[stateKey] = true;

                const $wrap = $('<div/>').css("white-space", "pre-wrap");
                $wrap.attr('title', this._translate('expand')).tooltip({container: 'body', trigger: 'hover'});
                const $content = $('<div/>').text(cell[stateKey] ? preview : lines.join("\n"));
                $wrap.append($content);

                onRendered(() => {
                    this._onCellRendered(cell, formatterParams);
                    const $td = $(cell.getElement());

                    $td.off("click.expandCollapse").on("click.expandCollapse", (e) => {
                        e.stopPropagation(); // if rowSelect is set, this will prevent the row from being selected

                        cell[stateKey] = !cell[stateKey];
                        $content.text(cell[stateKey] ? preview : lines.join("\n"));
                        this.normalizeRowHeight();
                    });
                });

                return $wrap[0];
            }
        }
    }

    show_edit_dialog(event, endpoint, editDlg) {
        return new Promise((resolve, rejects) => {
            let urlMap = {};
            let server_params = this.options.requestHandler({});

            urlMap['frm_' + editDlg] = endpoint;
            mapDataToFormUI(urlMap, server_params).done((payload) => {
                // update selectors
                formatTokenizersUI();
                // clear validation errors (if any)
                clearFormValidation('frm_' + editDlg);
                let target = $('#' + editDlg);
                if (target.hasClass('modal')) {
                    // show dialog and hook draggable event on first show
                    target.modal({ backdrop: 'static', keyboard: false });
                    if (!target.hasClass('modal_draggable')) {
                        target.addClass('modal_draggable');
                        let height = 0, width = 0, ypos = 0, xpos = 0;
                        let top_boundary = parseInt($("section.page-content-main").css('padding-top'))
                            + parseInt($("main.page-content").css('padding-top'))
                            - parseInt($("div.modal-dialog").css('margin-top'));
                        let this_header = target.find('.modal-header');
                        this_header.css("cursor", "move");
                        this_header.on('mousedown', function (e) {
                            this_header.addClass("drag");
                            height = target.outerHeight();
                            width = target.outerWidth();
                            ypos = target.offset().top + height - e.pageY;
                            xpos = target.offset().left + width - e.pageX;
                        });
                        $(document.body).on('mousemove', function (e) {
                            let itop = e.pageY + ypos - height;
                            let ileft = e.pageX + xpos - width;
                            if (this_header.hasClass("drag") && itop >= top_boundary) {
                                target.offset({ top: itop, left: ileft });
                            }
                        }).on('mouseup mouseleave', function (e) {
                            this_header.removeClass("drag");
                        });
                    } else {
                        // reset to starting position (remove drag distance)
                        target.css('top', '').css('left', '');
                    }
                } else {
                    // when edit dialog isn't a modal, fire click event
                    target.click();
                }

                if (this.options.onBeforeRenderDialog) {
                    this.options.onBeforeRenderDialog(payload).done(function () {
                        resolve();
                    });
                } else {
                    resolve();
                }
            });
        });
    }

    _internalSorters() {
        return {
            memsize: (a, b, aRow, bRow, column, dir, sorterParams) => {
                const modifiers = ['', 'K', 'M', 'G', 'T', 'P', 'E', 'Z', 'Y'];

                function parseMemValue(value) {
                    if (typeof value !== 'string') return 0;

                    value = value.trim();

                    let num = parseFloat(value);
                    let modifier = value.slice(-1).toUpperCase();

                    // Check if the last char is actually a unit
                    if (isNaN(modifier)) {
                        for (let exponent = modifiers.length - 1; exponent >= 0; exponent--) {
                            if (modifier === modifiers[exponent]) {
                                return num * Math.pow(1024, exponent);
                            }
                        }
                    }

                    // No modifier match (or modifier is part of number), just return number
                    return num;
                }

                const aVal = parseMemValue(a);
                const bVal = parseMemValue(b);

                return aVal - bVal;
            }
        };
    }

    /**
    * init / clear save button
    */
    init_save_btn(editDlg) {
        let saveDlg = $("#btn_" + editDlg + "_save").unbind('click');
        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
        return saveDlg;
    }

    /**
    * add event
    */
    command_add(event, cell = null, override = null) {
        event.stopPropagation();
        let editDlg = override?.dialog ?? this.$compatElement.attr('data-editDialog');
        if (editDlg !== undefined) {
            let saveDlg = this.init_save_btn(editDlg);
            const getEndpoint = override?.get ?? this.crud.get;
            const addEndpoint = override?.add ?? this.crud.add;
            $("#" + editDlg + " i.model-header-icon").attr('class', 'model-header-icon fa fa-plus');
            this.show_edit_dialog(event, getEndpoint, editDlg).then(() => {
                $('#' + editDlg).trigger('opnsense_bootgrid_mapped', ['add']);
                saveDlg.click(() => {
                    if (saveDlg.find('i').hasClass('fa-spinner')) {
                        return;
                    }
                    saveDlg.find('i').addClass("fa fa-spinner fa-pulse");
                    saveFormToEndpoint(addEndpoint, 'frm_' + editDlg, () => {
                        if ($('#' + editDlg).hasClass('modal')) {
                            $("#" + editDlg).modal('hide');
                        } else {
                            $("#" + editDlg).change();
                        }
                        this.expandGroupBy(editDlg);
                        this.expandDataTree();
                        this._reload(true);
                        this.showSaveAlert();
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    }, true, function () {
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    });
                });
            });
        } else {
            console.log("[grid] action get or data-editDialog missing")
        }
    }

    /**
    * animate alert when saved
    */
    showSaveAlert() {
        $(document).trigger("settings-changed", [this.options.applyScope]);

        // XXX backwards compatibility
        let editAlert = this.$compatElement.attr('data-editAlert');
        if (editAlert !== undefined) {
            $("#" + editAlert).slideDown(1000, function () {
                setTimeout(function () {
                    $("#" + editAlert).not(":animated").slideUp(2000);
                }, 2000);
            });
        }
    }

    /**
    * edit event
    */
    command_edit(event, cell = null, uuid = null, override = null) {
        if (uuid === null)
            event.stopPropagation();
        let editDlg = override?.dialog ?? this.$compatElement.attr('data-editDialog');
        if (editDlg !== undefined) {
            $("#" + editDlg + " i.model-header-icon").attr('class', 'model-header-icon fa fa-pencil');
            if (uuid === null)
                uuid = $(event.currentTarget).data('row-id') ?? '';
            let saveDlg = this.init_save_btn(editDlg);
            const getEndpoint = override?.get ?? this.crud.get;
            const setEndpoint = override?.set ?? this.crud.set;
            this.show_edit_dialog(event, getEndpoint + uuid, editDlg).then(() => {
                saveDlg.unbind('click').click(() => {
                    if (saveDlg.find('i').hasClass('fa-spinner')) {
                        return;
                    }
                    saveDlg.find('i').addClass("fa fa-spinner fa-pulse");
                    saveFormToEndpoint(setEndpoint + uuid, 'frm_' + editDlg, () => {
                        if ($('#' + editDlg).hasClass('modal')) {
                            $("#" + editDlg).modal('hide');
                        } else {
                            $("#" + editDlg).change();
                        }
                        this.expandGroupBy(editDlg);
                        this.expandDataTree();
                        this._reload(true);
                        this.showSaveAlert();
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    }, true, () => {
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    });
                });
                $('#' + editDlg).trigger('opnsense_bootgrid_mapped', ['edit']);
            });
        } else {
            console.log("[grid] action get or data-editDialog missing")
        }
    }

    /**
    * delete event
    */
    command_delete(event, cell = null, uuid = null, override = null) {
        event.stopPropagation();
        uuid = uuid ?? $(event.currentTarget).data('row-id');
        stdDialogRemoveItem(this._translate('removeWarning'), () => {
            const endpoint = override?.del ?? this.crud.del;
            ajaxCall(endpoint + uuid, {}, (data, status) => {
                // reload grid after delete
                this._reload(true);
                this.showSaveAlert();
            });
        });
    }

    /**
    * delete selected event
    */
    command_delete_selected(event) {
        event.stopPropagation();
        stdDialogRemoveItem(this._translate('removeWarning'), () => {
            const rows = this.table.getSelectedData();
            if (!rows.length) return;

            const key = this.options.datakey;
            const ids = rows.map(r => r[key]);
            const size = this.options.batchDelete ? this.options.batchDeleteSize : 1;
            const batches = Array.from({ length: Math.ceil(ids.length / size) }, (_, i) => ids.slice(i * size, (i + 1) * size));

            $.when.apply(null, batches.map(b => ajaxCall(`${this.crud.del}${b.join(",")}`, {}, null)))
                .done(() => (this._reload(true), this.showSaveAlert()));
        });
    }

    /**
    * copy event
    */
    command_copy(event, cell = null, uuid = null, override = null) {
        event.stopPropagation();
        const editDlg = override?.dialog ?? this.$compatElement.attr('data-editDialog');
        if (editDlg !== undefined) {
            $("#" + editDlg + " i.model-header-icon").attr('class', 'model-header-icon fa fa-clone');
            uuid = uuid ?? $(event.currentTarget).data('row-id');
            const urlMap = {};
            const getEndpoint = override?.get ?? this.crud.get;
            const addEndpoint = override?.add ?? this.crud.add;
            urlMap['frm_' + editDlg] = getEndpoint + uuid + "?fetchmode=copy";
            mapDataToFormUI(urlMap).done(() => {
                // update selectors
                formatTokenizersUI();
                $('.selectpicker').selectpicker('refresh');
                // clear validation errors (if any)
                clearFormValidation('frm_' + editDlg);

                if ($('#' + editDlg).hasClass('modal')) {
                    // show dialog
                    $('#' + editDlg).modal({ backdrop: 'static', keyboard: false });
                } else {
                    // when edit dialog isn't a modal, fire click event
                    $('#' + editDlg).click();
                }
                // define save action
                let saveDlg = this.init_save_btn(editDlg);
                saveDlg.click(() => {
                    if (saveDlg.find('i').hasClass('fa-spinner')) {
                        return;
                    }
                    saveDlg.find('i').addClass("fa fa-spinner fa-pulse");
                    saveFormToEndpoint(addEndpoint, 'frm_' + editDlg, () => {
                        if ($('#' + editDlg).hasClass('modal')) {
                            $("#" + editDlg).modal('hide');
                        } else {
                            $("#" + editDlg).change();
                        }
                        this.expandGroupBy(editDlg);
                        this.expandDataTree();
                        this._reload(true);
                        this.showSaveAlert();
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    }, true, function () {
                        saveDlg.find('i').removeClass("fa fa-spinner fa-pulse");
                    });
                });
                $('#' + editDlg).trigger('opnsense_bootgrid_mapped', ['copy']);
            });
        } else {
            console.log("[grid] action get or data-editDialog missing")
        }
    }

    /**
    * info event
    */
    command_info(event) {
        event.stopPropagation();
        const uuid = $(event.currentTarget).data('row-id');
        ajaxGet(this.crud['info'] + uuid, {}, (data, status) => {
            if (status === 'success') {
                const title = data['title'] || "Information";
                const message = data['message'] || "A Message";
                const close = data['close'] || "Close";
                stdDialogInform(title, message, close, undefined, "info");
            }
        });
    }

    /**
    * toggle event
    */
    command_toggle(event, cell = null, uuid = null, override = null) {
        event.stopPropagation();
        uuid = uuid ?? $(event.currentTarget).data('row-id');
        $(event.currentTarget).removeClass('fa-check-square-o fa-square-o').addClass("fa-spinner fa-pulse");
        const endpoint = override?.toggle ?? this.crud.toggle;
        ajaxCall(endpoint + uuid, {}, (data, status) => {
            // reload grid after delete
            this._reload(true);
            this.showSaveAlert();
        });
    }

    command_toggle_selected(enable, event, override = null) {
        event.stopPropagation();
        const rows = this.table.getSelectedData();
        if (!rows.length) return;

        const key = this.options.datakey, on = enable ? "1" : "0";
        const endpoint = override?.toggle ?? this.crud.toggle;
        const ids = rows.map(r => r[key]);
        const size = this.options.batchToggle ? this.options.batchToggleSize : 1;
        const batches = Array.from({ length: Math.ceil(ids.length / size) }, (_, i) => ids.slice(i * size, (i + 1) * size));

        $.when.apply(null, batches.map(b => ajaxCall(`${endpoint}${b.join(",")}/${on}`, {}, null)))
            .done(() => (this._reload(true), this.showSaveAlert()));
    }

    getTable() {
        return this.table;
    }

    /**
     * jQuery.bootgrid backwards compatibility functions
     */

    append(rows) {
        this.table.addData(rows);
    }

    replace(rows) {
        if (!Array.isArray(rows) || rows.length === 0) {
            throw new Error('Cannot replace without data. Use clear() to clear data, or reload() to refresh');
        }

        this.table.replaceData(rows);
    }

    clear() {
        if (this.tableInitialized) {
            this.table.clearData();
        }
    }

    reload() {
        this._reload();
    }

    getRowCount() {
        return this.curRowCount;
    }

    getSelectedRows() {
        return this.table.getSelectedData().map(row => row[this.options.datakey]);
    }

    getCurrentRows() {
        return this.table.getData();
    }

    getCurrentPage() {
        return this.table.getPage();
    }

    destroy() {
        this._destroyTable();
    }

    setColumns(columns) {
        let redraw = false;
        this.table.getColumns().forEach((col) => {
            const def = col.getDefinition();
            if (columns.includes(def.field)) {
                redraw = true;
                col._silentToggle = true;
                col.show();
                $(`input.${this.id}-columnselect-input[name="${def.field}"]`).prop('checked', true);
                delete col._silentToggle;
            }
        });

        if (redraw) {
            this.table.redraw();
        }
    }

    unsetColumns(columns) {
        let redraw = false;
        this.table.getColumns().forEach((col) => {
            const def = col.getDefinition();
            if (columns.includes(def.field)) {
                redraw = true;
                col._silentToggle = true;
                col.hide();
                $(`input.${this.id}-columnselect-input[name="${def.field}"]`).prop('checked', false);
                delete col._silentToggle;
            }
        });

        if (redraw) {
            this.table.redraw();
        }
    }

    setAsyncDataSourceEnabled(name, enabled) {
        const source = this.asyncDataSources.get(name);
        if (!source) {
            throw new Error(`Unknown async data source '${name}'`);
        }

        source.active = enabled;
        this._redrawAsyncDataSource(source);
        if (enabled) {
            this._loadAsyncDataSources();
        }
    }

    search(value, event) {
        this._search(value, event);
    }

    select(ids) {
        ids.forEach((id) => {
            this.table.selectRow(id);
        })
    }

    getSearchPhrase() {
        return this.searchPhrase;
    }

    setPersistence(value) {
        this._setPersistence(value);
    }
}
