{#
 # Copyright (c) 2018-2026 Deciso B.V.
 # All rights reserved.
 #
 # Redistribution and use in source and binary forms, with or without modification,
 # are permitted provided that the following conditions are met:
 #
 # 1. Redistributions of source code must retain the above copyright notice,
 #    this list of conditions and the following disclaimer.
 #
 # 2. Redistributions in binary form must reproduce the above copyright notice,
 #    this list of conditions and the following disclaimer in the documentation
 #    and/or other materials provided with the distribution.
 #
 # THIS SOFTWARE IS PROVIDED “AS IS” AND ANY EXPRESS OR IMPLIED WARRANTIES,
 # INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 # AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 # AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 # OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 # SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 # INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 # CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 # ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 # POSSIBILITY OF SUCH DAMAGE.
 #}

<link href="{{ cache_safe('/ui/css/flags/flag-icon.css') }}" rel="stylesheet">
<style>
    .tokenize-dropdown > .dropdown-menu {
        max-height: min(320px, 50vh);
        overflow-y: auto;
    }

    .bootstrap-select .dropdown-header.geoip-region {
        cursor: pointer;
        font-size: inherit;
        color: inherit;
    }

    .bootstrap-select .dropdown-header.geoip-region:hover {
        background-color: color-mix(in srgb, currentColor 5%, transparent);
    }

    .label.label-sm {
        display: inline-flex;
        align-items: center;
        height: 18px;
        padding: 0 6px;
        border-radius: 50%;
    }

    #category_filter_container,
    #type_filter_container {
        float: none !important;
        flex: 1 1 150px;
        min-width: 0;
        max-width: 400px;
    }

    #category_filter_container .bootstrap-select,
    #type_filter_container .bootstrap-select {
        flex: 1 1 auto;
        min-width: 0;
    }

    @media (max-width: 1024px) {
        #category_filter_container,
        #type_filter_container {
            flex: 1 1 100%;
            max-width: 100%;
            margin: 0;
        }
    }

</style>
<script>
    $( document ).ready(function() {
        $("#{{ formGridAlias['table_id'] }}").UIBootgrid({
            search:'/api/firewall/alias/search_item',
            get:'/api/firewall/alias/get_item/',
            set:'/api/firewall/alias/set_item/',
            add:'/api/firewall/alias/add_item/',
            del:'/api/firewall/alias/del_item/',
            toggle:'/api/firewall/alias/toggle_item/',
            options:{
                triggerEditFor: getUrlHash('edit'),
                virtualDOM: true,
                requestHandler: function(request){
                    if ( $('#type_filter').val().length > 0) {
                        request['type'] = $('#type_filter').val();
                    }
                    if ( $('#category_filter').val().length > 0) {
                        request['category'] = $('#category_filter').val();
                    }
                    return request;
                },
                headerFormatters: {
                    enabled: function (column) {
                        return '<i class="fa-solid fa-fw fa-check-square" data-toggle="tooltip" title="{{ lang._('Enabled') }}"></i>';
                    },
                    categories: function (column) {
                        return '<i class="fa-solid fa-fw fa-tag" data-toggle="tooltip" title="{{ lang._("Categories") }}"></i>';
                    }
                },
                formatters: {
                    rowtoggle: function (column, row) {
                        if (!row.uuid.includes('-')) {
                            return '<span class="fa fa-fw fa-check-square-o"></span>';
                        } else if (parseInt(row[column.id], 2) === 1) {
                            return '<span style="cursor: pointer;" class="fa fa-fw fa-check-square-o command-toggle bootgrid-tooltip" data-value="1" data-row-id="' + row.uuid + '"></span>';
                        } else {
                            return '<span style="cursor: pointer;" class="fa fa-fw fa-square-o command-toggle bootgrid-tooltip" data-value="0" data-row-id="' + row.uuid + '"></span>';
                        }
                    },
                    category: function (column, row) {
                        return (row.category_colors || []).map(category => {
                            const color = category.color ? ` style="color:${htmlSafe(category.color)};"` : '';
                            return `<span class="category-icon" data-toggle="tooltip" title="${htmlSafe(category.name)}">
                                        <i class="fa fa-fw fa-tag"${color}></i>
                                    </span>`;
                        }).join(' ');
                    },
                    timestamp: function (column, row) {
                        if (row[column.id] && row[column.id].includes('.')) {
                            return row[column.id].split('.')[0].replace('T', ' ');
                        }
                        return row[column.id];
                    },
                    alias_content: function (column, row) {
                        if (['internal', 'external', 'authgroup'].includes(row.type)) {
                            return $("<span/>")
                                .append($("<i/>", {class: "fa fa-fw fa-random"}))
                                .append(document.createTextNode(" {{ lang._('dynamic') }}"))[0];
                        } else {
                            return row[column.id];
                        }
                    }
                }
            },
            commands: {
                edit: {
                    filter: (cell) => cell.getData().uuid.includes('-')
                },
                copy: {
                    filter: (cell) => cell.getData().uuid.includes('-')
                },
                delete: {
                    filter: (cell) => cell.getData().uuid.includes('-')
                }
            },
        });

        let filtersInitialized = false;
        $("#type_filter, #category_filter").on('changed.bs.select', function(){
            if (!filtersInitialized) return;
            $('#{{ formGridAlias["table_id"] }}').bootgrid('reload');
        });

        $("#{{ formGridAlias['table_id'] }}").bootgrid().on("loaded.rs.jquery.bootgrid", function (e){
            // network content field should only contain valid aliases, we need to fetch them separately
            // since the form field misses context
            ajaxGet("/api/firewall/alias/list_network_aliases", {}, function(data){
                $("#network_content").empty();
                $.each(data, function(alias, value) {
                    let $opt = $("<option/>").val(alias).text(value.name);
                    $opt.data('subtext', value.description);
                    $("#network_content").append($opt);
                });
                $("#network_content").val($("#alias\\.content").val()).selectpicker('refresh');
            });

            /**
             * export all configured aliases to json
             */
             $("#exportbtn").unbind('click').click(function(){
                let selected_rows = $("#{{ formGridAlias['table_id'] }}").bootgrid("getSelectedRows");
                let params = {};
                if (selected_rows.length > 0) {
                    params['ids'] = selected_rows;
                }
                ajaxCall("/api/firewall/alias/export", params, function(data, status){
                    if (data.aliases) {
                    let output_data = JSON.stringify(data, null, 2);
                    let a_tag = $('<a></a>').attr('href','data:application/json;charset=utf8,' + encodeURIComponent(output_data))
                        .attr('download','aliases.json').appendTo('body');

                    a_tag.ready(function() {
                        if ( window.navigator.msSaveOrOpenBlob && window.Blob ) {
                            var blob = new Blob( [ output_data ], { type: "text/csv" } );
                            navigator.msSaveOrOpenBlob( blob, 'aliases.json' );
                        } else {
                            a_tag.get(0).click();
                        }
                    });
                    }
                });
            });

            /**
             * import aliases from json file
             */
            $("#importbtn").unbind('click').click(function(){
                let $msg = $("<div/>");
                let $imp_file = $("<input type='file' id='import_filename' />");
                let $table = $("<table class='table table-condensed'/>");
                let $tbody = $("<tbody/>");
                $table.append(
                $("<thead/>").append(
                    $("<tr>").append(
                    $("<th/>").text("{{ lang._('source')}}")
                    ).append(
                    $("<th/>").text("{{ lang._('message')}}")
                    )
                )
                );
                $table.append($tbody);
                $table.append(
                $("<tfoot/>").append(
                    $("<tr/>").append($("<td colspan='2'/>").text(
                    "{{ lang._('Please note that none of the aliases provided are imported due to the errors above')}}"
                    ))
                )
                );

                $imp_file.click(function(){
                    // make sure upload resets when new file is provided (bug in some browsers)
                    this.value = null;
                });
                $msg.append($imp_file);
                $msg.append($("<hr/>"));
                $msg.append($table);
                $table.hide();


                BootstrapDialog.show({
                title: "{{ lang._('Import aliases') }}",
                message: $msg,
                type: BootstrapDialog.TYPE_INFO,
                draggable: true,
                buttons: [{
                    label: '<i class="fa fa-cloud-upload" aria-hidden="true"></i>',
                    action: function(sender){
                        $table.hide();
                        $tbody.empty();
                        if ($imp_file[0].files[0] !== undefined) {
                            const reader = new FileReader();
                            reader.readAsBinaryString($imp_file[0].files[0]);
                            reader.onload = function(readerEvt) {
                                let import_data = null;
                                try {
                                    import_data = JSON.parse(readerEvt.target.result);
                                } catch (error) {
                                    $tbody.append(
                                        $("<tr/>").append(
                                        $("<td>").text("*")
                                        ).append(
                                        $("<td>").text(error)
                                        )
                                    );
                                    $table.show();
                                }
                                if (import_data !== null) {
                                    ajaxCall("/api/firewall/alias/import", {'data': import_data}, function(data,status) {
                                        if (data.validations !== undefined) {
                                            Object.keys(data.validations).forEach(function(key) {
                                                $tbody.append(
                                                    $("<tr/>").append(
                                                    $("<td>").text(key)
                                                    ).append(
                                                    $("<td>").text(data.validations[key])
                                                    )
                                                );
                                            });
                                            $table.show();
                                        } else {
                                            sender.close();
                                        }
                                    });
                                }
                            }
                        }
                    }
                },{
                    label: "{{ lang._('Close') }}",
                    action: function(sender){
                        sender.close();
                    }
                }]
                });
            });
        });

        $("#category_filter").fetch_options(
            '/api/firewall/alias/list_categories',
            {},
            function (data) {
                if (!data.rows) return [];
                return data.rows.map(row => {
                    const optVal = $('<div/>').text(row.name).html();
                    const bgColor = row.color ? ` style="background:#${row.color};"` : '';
                    return {
                        value: row.uuid,
                        label: row.name,
                        'data-content': row.used > 0
                            ? `<span>${optVal} <span class="label label-sm"${bgColor}>${row.used}</span></span>`
                            : undefined
                    };
                });
            },
            false,
            function () {
                filtersInitialized = true;
            },
            true  // render_html
        );
        $('#category_filter').parent().find('.dropdown-toggle').prepend('<i class="fa fa-tag" style="margin-right: 6px;"></i>');

        /**
         * show tables limits, counts and alerts
         **/
        function get_aliases_stat() {
            ajaxGet("/api/firewall/alias/get_table_size", {}, function(data){
                perc_full = Math.round(100*data.used/data.size);
                $('#room_left').attr('aria-valuenow', perc_full + '%').css("width", perc_full + "%");
                $('#entries_bar > span > span').text(perc_full + "% (" + data.used + "/" + data.size + ")");
                bar_color = (perc_full > 50) ? "orangered" : (perc_full < 50 && perc_full > 30) ? "yellowgreen" : "greenyellow";
                $('#room_left').css("background-color", bar_color);
            });
        }

        /**
         * Populate the generated GeoIP fields, grouping countries by region.
         */
        ajaxGet("/api/firewall/alias/list_countries", {}, function(data){
            const countries = Object.entries(data).sort((a, b) => a[1].name.localeCompare(b[1].name));
            const regions = [...new Set(Object.values(data).map(item => item.region).filter(region => region != null))].sort();
            $("#geoip_content").empty();
            regions.forEach(function(region, index) {
                const group = $("<optgroup/>").attr('label', region)
                    .addClass('geoip-region geoip-region-' + index);
                countries.forEach(function([country, item]) {
                    if (item.region === region) {
                        group.append($("<option/>").val(country).text(htmlDecode(item.name))
                            .attr('data-icon', 'flag-icon flag-icon-' + country.toLowerCase() + ' flag-icon-squared'));
                    }
                });
                $("#geoip_content").append(group);
            });
            $("#geoip_content").val($("#alias\\.content").val()).selectpicker('refresh');

            // Toggle the entire region, including countries hidden by the search.
            $("#geoip_content optgroup").each(function(index) {
                const options = $(this).find('option:not(:disabled)');
                $("#geoip_content").data('selectpicker').$menuInner.on('click',
                    '.dropdown-header.geoip-region-' + index, function() {
                        const allSelected = options.filter(':selected').length === options.length;
                        options.prop('selected', !allSelected);
                        $("#geoip_content").selectpicker('refresh').trigger('change');
                    }
                );
            });
        });

        /**
         * fetch user groups
         **/
        ajaxGet("/api/firewall/alias/list_user_groups", {}, function(data){
            $("#authgroup_content").empty();
            $.each(data, function(alias, value) {
                let $opt = $("<option/>").val(alias).text(value.name);
                $opt.data('subtext', value.description);
                $("#authgroup_content").append($opt);
            });
            $("#authgroup_content").val($("#alias\\.content").val()).selectpicker('refresh');
        });


        /**
         * Replicate the specialized content selections to the model field.
         */
        $("#network_content, #authgroup_content, #geoip_content").change(function(){
            let target = $(this);
            let $content = $("#alias\\.content");
            $content.unbind('tokenize:tokens:change');
            $content.tokenize2().trigger('tokenize:clear');
            target.each(function () {
                $.each($(this).val(), function(key, item){
                    $content.tokenize2().trigger('tokenize:tokens:add', item);
                });
            });
            $content.tokenize2().trigger('tokenize:select');
            $content.tokenize2().trigger('tokenize:dropdown:hide');
            // link on change event back
            $content.on('tokenize:tokens:change', function(e, value){
                $content.change();
            });
            $content.change();
        });

        ["network_content", "authgroup_content", "geoip_content"].forEach(function(id) {
            $("#clear-options_" + id + ", #select-options_" + id).click(function() {
                $("#" + id).change();
            });
        });

        $("#alias\\.authtype").change(function() {
            $("#row_alias\\.username").hide();
            $("#row_alias\\.password").hide();
            if (!['urljson', 'urltable', 'url'].includes($("#alias\\.type").val())) {
                return;
            }
            switch ($(this).val()) {
                case 'Basic':
                    $("#row_alias\\.username").show();
                    $("#alias\\.username").attr('placeholder', '{{lang._('Username')}}');
                    $("#row_alias\\.password").show();
                    $("#alias\\.password").attr('placeholder', '{{lang._('Password')}}');
                    break;
                case 'Bearer':
                    $("#row_alias\\.password").show();
                    $("#alias\\.password").attr('placeholder', '{{lang._('API token')}}');
                    break;
                case 'Header':
                    $("#row_alias\\.username").show();
                    $("#alias\\.username").attr('placeholder', '{{lang._('HTTP Header')}}');
                    $("#row_alias\\.password").show();
                    $("#alias\\.password").attr('placeholder', '{{lang._('API token')}}');
                    break;
            }
        });

        /**
         * Type selector, show correct type input.
         */
        $("#alias\\.type").change(function(){
            if ($("#to-select_alias\\.content").is(':visible')) {
                /* leave text-edit mode before switching view */
                $("#to-select_alias\\.content").click();
            }
            $("#row_alias\\.content, #row_network_content, #row_authgroup_content, #row_geoip_content").hide();
            $("#row_alias\\.proto").hide();
            $("#row_alias\\.updatefreq").hide();
            $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default: no periodic refresh') }}');
            $("#row_alias\\.authtype, #row_alias\\.username, #row_alias\\.password").hide();
            $("#row_alias\\.interface").hide();
            $("#row_alias\\.path_expression").hide();
            $("#row_alias\\.expire").hide();
            switch ($(this).val()) {
                case 'authgroup':
                    $("#row_authgroup_content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: 1 second') }}');
                    break;
                case 'geoip':
                    $("#row_geoip_content").show();
                    $("#row_alias\\.proto").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: 1 day') }}');
                    break;
                case 'asn':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.proto").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: 1 day') }}');
                    break;
                case 'external':
                    $("#row_alias\\.expire").show();
                    break;
                case 'networkgroup':
                    $("#row_network_content").show();
                    $("#row_alias\\.updatefreq").show();
                    break;
                case 'dynipv6host':
                    $("#row_alias\\.interface").show();
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: 1 second') }}');
                    break;
                case 'urljson':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.path_expression").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#row_alias\\.authtype").show();
                    $("#alias\\.authtype").change();
                    break;
                case 'urltable':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#row_alias\\.authtype").show();
                    $("#alias\\.authtype").change();
                    break;
                case 'host':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: %s seconds') }}'.replace('%s', '{{ hostResolveInterval }}'));
                    break;
                case 'url':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#row_alias\\.authtype").show();
                    $("#alias\\.authtype").change();
                    break;
                case 'network':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    break;
                case 'mac':
                    $("#row_alias\\.content").show();
                    $("#row_alias\\.updatefreq").show();
                    $("#alias\\.updatefreq").attr('placeholder', '{{ lang._('Default TTL: 30 seconds') }}');
                    break;
                case 'port':
                    $("#row_alias\\.content").show();
                    break;
                case 'internal':
                    $("#row_alias\\.content").show();
                    break;
                default:
                    $("#row_alias\\.content").show();
                    break;
            }
            if ($(this).val() === 'port') {
                $("#row_alias\\.counters").hide();
            } else {
                $("#row_alias\\.counters").show();
            }
        });

        /**
         * Push model content to the specialized selectors without triggering their change handlers.
         */
        $("#alias\\.content").change(function(){
            var items = $(this).val();
            ['#authgroup_content', '#network_content', '#geoip_content'].forEach(function(target){
                $(target).each(function(){
                    var content_item = $(this);
                    content_item.val([]);
                    for (var i=0; i < items.length; ++i) {
                        content_item.find('option[value="' + $.escapeSelector(items[i]) + '"]').prop("selected", true);
                    }
                });
                $(target).selectpicker('refresh');
            });
        });

        function loadSettings() {
            let data_get_map = {'frm_GeopIPSettings':"/api/firewall/alias/get_geo_ip"};
            mapDataToFormUI(data_get_map).done(function(data){
                if (data.frm_GeopIPSettings.alias.geoip.usages) {
                    if (!data.frm_GeopIPSettings.alias.geoip.subscription && !data.frm_GeopIPSettings.alias.geoip.address_count) {
                        let $msg = "{{ lang._('In order to use GeoIP, you need to configure a source in the GeoIP settings tab') }}";
                        BootstrapDialog.show({
                          title: "{{ lang._('GeoIP') }}",
                          message: $msg,
                          type: BootstrapDialog.TYPE_INFO,
                          buttons: [{
                              label: "{{ lang._('Close') }}",
                              action: function (sender) {
                                  sender.close();
                              }
                          }]
                        });
                    }
                }
                formatTokenizersUI();
                $('.selectpicker').selectpicker('refresh');
                get_aliases_stat();
            });
        }
        loadSettings();

        // update geoip button
        $('#geoip_update_btn').SimpleActionButton();

        // update bogons button
        $('#update_bogons').SimpleActionButton();

        /**
         * reconfigure
         */
        $("#reconfigureAct").SimpleActionButton({
            onPreAction: function() {
                const dfObj = new $.Deferred();
                saveFormToEndpoint("/api/firewall/alias/set_geo_ip", 'frm_GeopIPSettings', function () { dfObj.resolve(); }, true, function () { dfObj.reject(); });
                return dfObj;
            },
            onAction: function(data, status){
                loadSettings();
            }
        });

        // update history on tab state and implement navigation
        if (window.location.hash != "") {
            $('a[href="' + window.location.hash + '"]').click();
        } else {
            $('a[href="#aliases"]').click();
        }

        $('.nav-tabs a').on('shown.bs.tab', function (e) {
            history.pushState(null, null, e.target.hash);
        });

        // move filter into action header
        $("#category_filter_container").detach().insertBefore('#{{ formGridAlias["table_id"] }}-header .search');
        $("#type_filter_container").detach().insertAfter('#category_filter_container');
        // alias size in service container
        $("#aliases_stat").detach().prependTo('#service_status_container');
        $("#service_status_container").css('width', '250px');
        $("#aliases_stat").tooltip({placement: 'bottom'});
    });
</script>

<div id="aliases_stat" title="{{ lang._('Current Tables Entries/Firewall Maximum Table Entries') }}">
    <div class="col-xs-1"><i class="fa fa-fw fa-info-circle"></i></div>
    <div id="entries_bar" class="progress" style="text-align: center;">
        <div id="room_left" class="progress-bar" role="progressbar" aria-valuenow="0%" aria-valuemin="0" aria-valuemax="100" style="width: 0%; z-index: 0;"></div>
        <span class="state_text" style="position:absolute;right:0;left:0;">
        <span>{{ lang._('loading data..') }}</span>
        </span>
    </div>
</div>
<ul class="nav nav-tabs" data-tabs="tabs" id="maintabs">
    <li><a data-toggle="tab" href="#aliases" id="aliases_tab">{{ lang._('Aliases') }}</a></li>
    <li><a data-toggle="tab" href="#geoip" id="geoip_tab">{{ lang._('GeoIP settings') }}</a></li>
    <li><a data-toggle="tab" href="#actions" id="actions_tab">{{ lang._('Actions') }}</a></li>
</ul>

<div class="tab-content content-box">
    <div id="aliases" class="tab-pane fade in">
        <div class="row">
            <section class="col-xs-12">
                <div class="content-box">
                    <div class="hidden">
                        <!-- filter per type container -->
                        <div id="type_filter_container" class="btn-group">
                            <select id="type_filter" data-title="{{ lang._('Filter type') }}" class="selectpicker" data-size="10" data-live-search="true" multiple="multiple" data-width="200px">
                                <option value="host">{{ lang._('Host(s)') }}</option>
                                <option value="network">{{ lang._('Network(s)') }}</option>
                                <option value="port">{{ lang._('Port(s)') }}</option>
                                <option value="url">{{ lang._('URL (IPs)') }}</option>
                                <option value="urltable">{{ lang._('URL Table (IPs)') }}</option>
                                <option value="urljson">{{ lang._('URL Table in JSON format (IPs)') }}</option>
                                <option value="geoip">{{ lang._('GeoIP') }}</option>
                                <option value="networkgroup">{{ lang._('Network group') }}</option>
                                <option value="mac">{{ lang._('MAC address') }}</option>
                                <option value="asn">{{ lang._('BGP ASN') }}</option>
                                <option value="dynipv6host">{{ lang._('Dynamic IPv6 Host') }}</option>
                                <option value="authgroup">{{ lang._('(OpenVPN) user groups') }}</option>
                                <option value="internal">{{ lang._('Internal (automatic)') }}</option>
                                <option value="external">{{ lang._('External (advanced)') }}</option>
                            </select>
                        </div>
                        <div id="category_filter_container" class="btn-group">
                            <select id="category_filter" data-title="{{ lang._('Categories') }}" class="selectpicker" data-live-search="true" data-size="30" multiple data-container="body">
                            </select>
                        </div>
                    </div>
                    {{ partial('layout_partials/base_bootgrid_table', formGridAlias + {
                        'command_width': '7em',
                        'grid_commands': {
                            'exportbtn': {
                                'class': 'btn btn-xs btn-default',
                                'title': lang._('download'),
                                'icon_class': 'fa fa-fw fa-cloud-download',
                                'data': {'toggle': 'tooltip'}
                            },
                            'importbtn': {
                                'class': 'btn btn-xs btn-default',
                                'title': lang._('upload'),
                                'icon_class': 'fa fa-fw fa-cloud-upload',
                                'data': {'toggle': 'tooltip'}
                            }
                        }
                    }) }}
                </div>
            </section>
        </div>
    </div>
    <div id="geoip" class="tab-pane fade in">
      {{ partial("layout_partials/base_form",['fields':formGeoIPSettings,'id':'frm_GeopIPSettings'])}}
    </div>
    <div id="actions" class="tab-pane fade in">
        <div class="content-box">
            <div class="col-md-12">
                <br/>
                <button id="geoip_update_btn" type="button" class="btn btn-primary" data-endpoint="/api/firewall/alias/update/geoip" data-label="{{ lang._('Update GeoIP') }}" data-error-title="{{ lang._('Error updating GeoIP') }}"></button>
                <button id="update_bogons" type="button" class="btn btn-primary" data-endpoint="/api/firewall/alias/update/bogons" data-label="{{ lang._('Update bogons') }}" data-error-title="{{ lang._('Error updating bogons') }}"></button>
                <br/>
                <br/>
            </div>
        </div>
    </div>
</div>
{{ partial('layout_partials/base_apply_button', {'data_endpoint': '/api/firewall/alias/reconfigure', 'data_exclude_scope': 'actions_tab'}) }}
{{ partial('layout_partials/base_dialog', {'fields': formDialogAlias, 'id': formGridAlias['edit_dialog_id'], 'label': lang._('Edit Alias')}) }}
