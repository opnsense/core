{#
 # Copyright (c) 2014-2025 Deciso B.V.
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

<style>
    .tooltip-inner {
        min-width: 250px;
    }

    .ids-alert-info > tbody > tr > td {
        padding-top: 2px !important;
        padding-bottom: 2px !important;
    }
    .ids-alert-info > tbody > tr > td:first-child {
        width: 150px;
    }
    @media (min-width: 768px) {
        .suricata-alert > .modal-dialog {
            width: 90%;
            max-width:1200px;
        }
    }
</style>

<script>

    $( document ).ready(function() {
        var interface_descriptions = {};

        /**
         * list all known classtypes and add to selection box
         */
        function updateRuleMetadata() {
            ajaxGet("/api/ids/settings/list_rule_metadata", {}, function(data, status) {
                if (status == "success") {
                    $('#rulemetadata').empty();
                    $.each(Object.assign({}, {'action': ['drop', 'alert'], 'status': ['enabled', 'disabled']}, data), function(key, values) {
                        let $optgroup = $("<optgroup/>");
                        $optgroup.prop('label', key);
                        for (let i=0; i < values.length ; ++i) {
                            $optgroup.append(
                              $("<option>").val(values[i]).text(values[i].substr(0, 50))
                                .attr('data-property', key)
                                .attr('data-value', values[i])
                                .attr('data-content', "<span class='badge'>"+key+"\\"+values[i].substr(0, 50)+"</span>")
                            );
                        }
                        $('#rulemetadata').append($optgroup);
                    });
                    $('.selectpicker').selectpicker('refresh');
                    // link on change event
                    $('#rulemetadata').on('change', function(){
                        $('#grid-installedrules').bootgrid('reload');
                    });
                }
            });
        }

        /**
         * update list of available alert logs
         */
        function updateAlertLogs() {
            ajaxGet("/api/ids/service/get_alert_logs", {}, function(data, status) {
                if (status == "success") {
                    $('#alert-logfile').html("");
                    $.each(data, function(key, value) {
                        if (value['sequence'] == undefined) {
                            $('#alert-logfile').append($("<option/>").data('filename', value['filename']).attr("value",'none').text(value['modified']));
                        } else {
                            $('#alert-logfile').append($("<option/>").data('filename', value['filename']).attr("value",value['sequence']).text(value['modified']));
                        }
                    });
                    $('.selectpicker').selectpicker('refresh');
                    // link on change event
                    $('#alert-logfile').on('change', function(){
                        $('#grid-alerts').bootgrid('reload');
                    });
                }
            });
        }

        /**
         * Add classtype / action to rule filter
         */
        function addRuleFilters(request) {
            $('#rulemetadata').find("option:selected").each(function(){
                let filter_name = $(this).data('property');
                if (request[filter_name] === undefined) {
                    request[filter_name] = $(this).data('value');
                } else {
                    request[filter_name] += "," + $(this).data('value');
                }
            });
            return request;
        }

        /**
         *  add filter criteria to log query
         */
        function addAlertQryFilters(request) {
            var selected_logfile =$('#alert-logfile').find("option:selected").val();
            var search_phrase = $("#inputSearchAlerts").val();

            // add loading overlay
            $('#processing-dialog').modal('show');
            $("#grid-alerts").bootgrid().on("loaded.rs.jquery.bootgrid", function (e){
                $('#processing-dialog').modal('hide');
            });

            if ( selected_logfile != "none") {
                request['fileid'] = selected_logfile;
            }
            request['searchPhrase'] = search_phrase;
            return request;
        }

        // load initial data
        function loadGeneralSettings() {
            // hide detect_custom fields when not applicable
            $("#ids\\.general\\.detect\\.Profile").change(function(){
                if ($("#ids\\.general\\.detect\\.Profile").val() == "custom") {
                    $(".detect_custom").closest("tr").removeClass("hidden");
                } else {
                    $(".detect_custom").closest("tr").addClass("hidden");
                }
            });
            $("#ids\\.general\\.mode").change(function(){
                $(".ids_mode").closest("tr").hide();
                $(".ids_mode_" + $(this).val()).closest("tr").show();
            });
            mapDataToFormUI({'frm_GeneralSettings':'/api/ids/settings/get'}).done(function(data){
                // set schedule updates link to cron
                $.each(data.frm_GeneralSettings.ids.general.UpdateCron, function(key, value) {
                    if (value.selected == 1) {
                        $("#scheduled_updates").attr("href","/ui/cron/item/open/"+key);
                        $("#scheduled_updates").show();
                    }
                });
                formatTokenizersUI();
                $('.selectpicker').selectpicker('refresh');
            });
        }

        /*************************************************************************************************************
         * UI load grids (on tab change)
         *************************************************************************************************************/

        let requiredTokens = [];

        function updateMissingTokenWarning() {
            if (!$("#grid-rule-files-settings").data('loaded')) {
                return;
            }
            const tokenValues = {};
            $(".rulesetprop").each(function() {
                tokenValues[$(this).data('id')] = ($(this).val() || '').trim();
            });
            const missing = requiredTokens.filter(function(prop) {
                return !tokenValues[prop];
            });
            const $msg = $("#rulesetTokenMessage");
            if (missing.length > 0) {
                $msg.html("{{ lang._('The following tokens are required by enabled rulesets:') }} ").append(
                    $('<b/>').text(missing.join(', '))
                ).show();
            } else {
                $msg.hide().empty();
            }
        }

        function initRulesetsGrid() {
            if (!$("#grid-rule-files").hasClass('tabulator')) {
                $("#grid-rule-files").UIBootgrid({
                    search:'/api/ids/settings/list_rulesets',
                    toggle:'/api/ids/settings/toggle_ruleset/',
                    datakey:'filename',
                    options:{
                        applyScope: 'ids-download',
                        bottomReserveElement: '#download_settings .grid-bottom-reserve',
                        rowCount: [-1],
                        responseHandler: function (response) {
                            requiredTokens = Array.isArray(response.required_properties) ? response.required_properties : [];
                            updateMissingTokenWarning();
                            return response;
                        },
                        formatters:{
                            rulesetlink: function (column, row) {
                                const raw = row[column.id];
                                if (!raw) {
                                    return '';
                                }
                                const url = htmlDecode(raw).trim();
                                if (!/^https?:\/\//i.test(url)) {
                                    return '';
                                }
                                return $('<a/>', {
                                    href: url,
                                    title: url,
                                    'aria-label': url,
                                    target: '_blank',
                                    rel: 'noopener noreferrer',
                                    'class': 'btn btn-xs btn-default'
                                }).append($('<span/>', {'class': 'fa fa-external-link fa-fw'}))[0];
                            },
                            rulets: function (column, row) {
                                return row[column.id] == null ? "{{ lang._('not installed') }}" : row[column.id];
                            }
                        }
                    }
                });
            } else {
                $('#grid-rule-files').bootgrid('reload');
            }
        }
        /**
         * load content on tab changes
         */
        $('a[data-toggle="tab"]').on('shown.bs.tab', function (e) {
            loadGeneralSettings();
            if (e.target.id == 'download_settings_tab') {
                // load file settings once before initializing the grid so height measurement accounts for them
                if (!$("#grid-rule-files-settings").data('loaded')) {
                    ajaxGet("/api/ids/settings/get_rulesetproperties", {}, function(data, status) {
                        if (status == "success") {
                            const $tbody = $("#grid-rule-files-settings > tbody").empty();
                            $.each(data['properties'], function(key, value) {
                                const $input = $('<input/>', {
                                    'type': 'text',
                                    'class': 'form-control rulesetprop',
                                    'size': 50,
                                    'aria-label': key
                                }).attr('data-id', key).val(htmlDecode(value)).on('input', function() {
                                    $(document).trigger("settings-changed", ['ids-download']);
                                    updateMissingTokenWarning();
                                });
                                $tbody.append(
                                    $('<tr/>').append(
                                        $('<td/>').append(
                                            $('<div class="control-label"/>').append(
                                                $('<i class="fa fa-info-circle fa-fw text-muted"/>'),
                                                ' ',
                                                $('<b/>').text(key)
                                            )
                                        ),
                                        $('<td/>').append($input)
                                    )
                                );
                            });
                            $("#grid-rule-files-settings").data('loaded', true);
                            if ($tbody.children().length > 0) {
                                $("#grid-rule-files-settings-container").show();
                            } else {
                                $("#grid-rule-files-settings-container").hide();
                            }
                            updateMissingTokenWarning();
                        }
                    }).always(function() {
                        if ($('#download_settings').hasClass('active')) {
                            initRulesetsGrid();
                        }
                    });
                } else {
                    initRulesetsGrid();
                }
            } else if (e.target.id == 'rule_tab'){
                // delay refresh for a bit
                setTimeout(updateRuleMetadata, 500);

                /**
                 * grid installed rules
                 */
                if (!$("#grid-installedrules").hasClass('tabulator')) {
                    let grid_installedrules = $("#grid-installedrules").UIBootgrid(
                        {   search:'/api/ids/settings/searchinstalledrules',
                            get:'/api/ids/settings/get_rule_info/',
                            set:'/api/ids/settings/set_rule/',
                            toggle:'/api/ids/settings/toggle_rule/',
                            datakey: 'sid',
                            options:{
                                applyScope: 'ids-rules',
                                virtualDOM: true,
                                batchToggleSize: 100,
                                requestHandler:addRuleFilters,
                                formatters:{
                                    rowtoggle: function (column, row) {
                                        const this_uuid = String(row.sid).replace(/\D/g, "");
                                        var toggle = " <button type=\"button\" class=\"btn btn-xs btn-default command-edit bootgrid-tooltip\" data-row-id=\"" + this_uuid + "\"><span class=\"fa fa-pencil fa-fw\"></span></button> ";
                                        if (parseInt(row[column.id], 2) == 1) {
                                            toggle += "&nbsp; <span style=\"cursor: pointer;\" class=\"fa fa-check-square-o fa-fw command-toggle bootgrid-tooltip\" data-value=\"1\" data-row-id=\"" + this_uuid + "\"></span>";
                                        } else {
                                            toggle += "&nbsp; <span style=\"cursor: pointer;\" class=\"fa fa-square-o fa-fw command-toggle bootgrid-tooltip\" data-value=\"0\" data-row-id=\"" + this_uuid + "\"></span>";
                                        }
                                        return toggle;
                                    }
                                },
                                onBeforeRenderDialog: function(payload) {
                                    // update form with dynamic fields
                                    let template_tr = $("#row___template__");
                                    $(".__rule__metadata_record").remove();
                                    template_tr.hide();
                                    if (payload.frm_DialogRule) {
                                        $.each(payload.frm_DialogRule, function(key, value){
                                            // ignore fixed fields and empty values
                                            if (['sid', 'rev', 'action', 'action_default',
                                                 'enabled', 'enabled_default', 'msg', 'reference'].includes(key)
                                                 || value === null) {
                                                return;
                                            }
                                            let new_tr = template_tr.clone();
                                            new_tr.prop("id", "row_" + key);
                                            new_tr.addClass("__rule__metadata_record");
                                            new_tr.html(new_tr.html().replace('__template__label__', key));
                                            if (key === 'reference_html') {
                                                value = $("<textarea/>").html(value).text();
                                            } else if (value.includes("\n")) {
                                              value = value.replaceAll("\n", "<br/>");
                                            }
                                            new_tr.find("#__template__").prop("id", key).html(value);
                                            new_tr.show();
                                            new_tr.insertBefore(template_tr);
                                        });
                                    }
                                    return (new $.Deferred()).resolve();
                                }
                            },
                        }
                    );
                    grid_installedrules.on("loaded.rs.jquery.bootgrid", function(){;
                        $("#dropSelectedRules").unbind('click').click(function(){
                            $("#dropSelectedRules > span").removeClass("fa-check-square-o").addClass("fa-spinner fa-pulse");
                            let ids = grid_installedrules.bootgrid('getSelectedRows').join(',');
                            ajaxCall('/api/ids/settings/toggle_rule/'+ids+"/drop", {}, function(data, status){
                                $("#dropSelectedRules > span").removeClass("fa-spinner fa-pulse").addClass("fa-check-square-o");
                                if (status === 'success' && data?.result === 'saved') {
                                    $(document).trigger("settings-changed", ['ids-rules']);
                                }
                                grid_installedrules.bootgrid("reload");
                            });
                        });
                        $("#alertSelectedRules").unbind('click').click(function(){
                            $("#alertSelectedRules > span").addClass("fa-spinner fa-pulse");
                            let ids = grid_installedrules.bootgrid('getSelectedRows').join(',');
                            ajaxCall('/api/ids/settings/toggle_rule/'+ids+"/alert", {}, function(data, status){
                                $("#alertSelectedRules > span").removeClass("fa-spinner fa-pulse").addClass("fa-check-square-o");
                                if (status === 'success' && data?.result === 'saved') {
                                    $(document).trigger("settings-changed", ['ids-rules']);
                                }
                                grid_installedrules.bootgrid("reload");
                            });
                        });
                    });

                } else {
                    $('#grid-installedrules').bootgrid('reload');
                }
            } else if (e.target.id == 'alert_tab') {
                updateAlertLogs();
                if (!$("#grid-alerts").hasClass('tabulator')) {
                    var grid_alerts = $("#grid-alerts").UIBootgrid({
                        search:'/api/ids/service/query_alerts',
                        get:'/api/ids/service/get_alert_info/',
                        options:{
                            virtualDOM: true,
                            multiSelect:false,
                            selection:false,
                            rowCount: [50, 100, 200, 500, 1000, 5000, 10000],
                            requestHandler:addAlertQryFilters,
                            labels: {
                                infos: "{{ lang._('Showing %s to %s') | format('{{ctx.start}}','{{ctx.end}}') }}"
                            },
                            formatters:{
                                info: function (column, row) {
                                    return "<button type=\"button\" class=\"btn btn-xs btn-default command-alertinfo bootgrid-tooltip\" title=\"{{ lang._('View') }}\" data-row-id=\"" + row.filepos + "/" + row.fileid + "\"><span class=\"fa fa-pencil fa-fw\"></span></button> ";
                                },
                                interface: function(column, row) {
                                    const iface = row[column.id];
                                    if (!iface || typeof iface !== 'string') {
                                        return '';
                                    }
                                    // IPS mode appends '^' to the interface
                                    const trimmed_iface = iface.trim().replace('^', '');
                                    return interface_descriptions[trimmed_iface] || trimmed_iface;
                                },
                            },
                        }
                    });
                    // tooltip wide fields in alert grid
                    grid_alerts.on("loaded.rs.jquery.bootgrid", function(){
                        $("#grid-alerts-header-extra").children().each(function(){
                            $(this).prependTo($("#grid-alerts-header > .row > .actionBar"));
                        });
                        $("#grid-alerts-header > .row > .actionBar > .search.form-group:last").hide();
                        $("#grid-alerts-header > .row > .actionBar > .actions.btn-group > .btn.btn-default").hide();
                        $("#grid-alerts > tbody > tr > td").each(function(){
                            if ($(this).outerWidth() < $(this)[0].scrollWidth) {
                                var grid_td = $("<span/>");
                                grid_td.html($(this).html());
                                grid_td.tooltip({title: $(this).text()});
                                $(this).html(grid_td);
                            }
                        });
                    });
                    // hook in alert details on alertinfo command
                    grid_alerts.on("loaded.rs.jquery.bootgrid", function(){
                        grid_alerts.find(".command-alertinfo").on("click", function(e) {
                            let uuid = $(this).data("row-id");
                            ajaxGet('/api/ids/service/get_alert_info/' + uuid, {}, function(data, status) {
                                    if (status == 'success') {
                                        ajaxGet("/api/ids/settings/get_rule_info/"+data['alert_sid'], {}, function(rule_data, rule_status) {
                                            var tbl = $('<table class="table table-condensed table-hover ids-alert-info"/>');
                                            var tbl_tbody = $("<tbody/>");
                                            var alert_fields = {};
                                            alert_fields['timestamp'] = "{{ lang._('Timestamp') }}";
                                            alert_fields['alert'] = "{{ lang._('Alert') }}";
                                            alert_fields['alert_sid'] = "{{ lang._('Alert sid') }}";
                                            alert_fields['proto'] = "{{ lang._('Protocol') }}";
                                            alert_fields['src_ip'] = "{{ lang._('Source IP') }}";
                                            alert_fields['dest_ip'] = "{{ lang._('Destination IP') }}";
                                            alert_fields['src_port'] = "{{ lang._('Source port') }}";
                                            alert_fields['dest_port'] = "{{ lang._('Destination port') }}";
                                            alert_fields['in_iface'] = "{{ lang._('Interface') }}";
                                            alert_fields['http.hostname'] = "{{ lang._('http hostname') }}";
                                            alert_fields['http.url'] = "{{ lang._('http url') }}";
                                            alert_fields['http.http_user_agent'] = "{{ lang._('http user_agent') }}";
                                            alert_fields['http.http_content_type'] = "{{ lang._('http content_type') }}";
                                            alert_fields['tls.subject'] = "{{ lang._('tls subject') }}";
                                            alert_fields['tls.issuerdn'] = "{{ lang._('tls issuer') }}";
                                            alert_fields['tls.session_resumed'] = "{{ lang._('tls session resumed') }}";
                                            alert_fields['tls.fingerprint'] = "{{ lang._('tls fingerprint') }}";
                                            alert_fields['tls.serial'] = "{{ lang._('tls serial') }}";
                                            alert_fields['tls.version'] = "{{ lang._('tls version') }}";
                                            alert_fields['tls.notbefore'] = "{{ lang._('tls notbefore') }}";
                                            alert_fields['tls.notafter'] = "{{ lang._('tls notafter') }}";

                                            $.each( alert_fields, function( fieldname, fielddesc ) {
                                                var data_ptr = data;
                                                $.each(fieldname.split('.'),function(indx, keypart){
                                                    if (data_ptr != undefined) {
                                                        data_ptr = data_ptr[keypart];
                                                    }
                                                });

                                                if (data_ptr != undefined) {
                                                    var row = $("<tr/>");
                                                    var intf = fieldname == 'in_iface' && typeof data_ptr === 'string' ? data_ptr.trim().replace('^' ,'') : '';
                                                    row.append($("<td/>").text(fielddesc));
                                                    if (fieldname == 'in_iface' && interface_descriptions[intf] != undefined) {
                                                        row.append($("<td/>").text(interface_descriptions[intf]));
                                                    } else {
                                                        row.append($("<td/>").text(data_ptr));
                                                    }
                                                    tbl_tbody.append(row);
                                                }
                                            });

                                            if (rule_data.action != undefined) {
                                                var alert_select = $('<select/>');
                                                var alert_enabled = $('<input type="checkbox"/>');
                                                if (rule_data.enabled == '1') {
                                                    alert_enabled.prop('checked', true);
                                                }
                                                $.each(rule_data.action, function(key, value){
                                                    var opt = $('<option/>').attr("value", key).text(value.value);
                                                    if (value.selected == 1) {
                                                        opt.attr('selected', 'selected');
                                                    }
                                                    alert_select.append(opt);
                                                });
                                                tbl_tbody.append(
                                                  $("<tr/>").append(
                                                    $("<td/>").text("{{ lang._('Configured action') }}"),
                                                    $("<td id='alert_sid_action'/>").append(
                                                      alert_enabled, $("<span/>").html("&nbsp; <strong>{{lang._('Enabled')}}</strong><br/>"), alert_select, $("<br/>")
                                                    )
                                                  )
                                                );
                                                alert_select.change(function(){
                                                    var rule_params = {'action': alert_select.val()};
                                                    if (alert_enabled.is(':checked')) {
                                                        rule_params['enabled'] = 1;
                                                    } else {
                                                        rule_params['enabled'] = 0;
                                                    }
                                                    ajaxCall("/api/ids/settings/set_rule/"+data['alert_sid'], rule_params, function() {
                                                        $("#alert_sid_action > small").remove();
                                                        $("#alert_sid_action").append($('<small/>').html("{{ lang._('Changes will be active after apply (rules tab)') }}"));
                                                    });
                                                });
                                                alert_enabled.change(function(){
                                                    alert_select.change();
                                                });
                                            }
                                            if (data['payload_printable'] != undefined && data['payload_printable'] != null) {
                                                tbl_tbody.append(
                                                  $("<tr/>").append(
                                                    $("<td colspan=2/>").append(
                                                      $("<strong/>").text("{{ lang._('Payload') }}")
                                                    )
                                                  )
                                                );

                                                var row = $("<tr/>");
                                                row.append( $("<td colspan=2/>").append($("<pre style='width:1100px'/>").html($("<code/>").text(data['payload_printable']))));
                                                tbl_tbody.append(row);
                                            }

                                            tbl.append(tbl_tbody);
                                            stdDialogInform("{{ lang._('Alert info') }}", tbl, "{{ lang._('Close') }}", undefined, "info", 'suricata-alert');
                                            alert_select.selectpicker('refresh');
                                      });
                                    }
                                });
                        }).end();
                  });
                } else {
                    $("#grid-alerts").bootgrid('reload');
                }
            } else if (e.target.id == 'userrules_tab') {
                if (!$("#grid-userrules").hasClass('tabulator')) {
                    $("#grid-userrules").UIBootgrid({
                        search:'/api/ids/settings/search_user_rule',
                        get:'/api/ids/settings/get_user_rule/',
                        set:'/api/ids/settings/set_user_rule/',
                        add:'/api/ids/settings/add_user_rule/',
                        del:'/api/ids/settings/del_user_rule/',
                        toggle:'/api/ids/settings/toggle_user_rule/',
                        options: {
                            applyScope: 'ids-rules',
                            virtualDOM: true,
                        }
                    });
                } else {
                    $("#grid-userrules").bootgrid('reload');
                }
            }
        });



        /*************************************************************************************************************
         * UI button Commands
         *************************************************************************************************************/

        /**
         * save settings and reconfigure ids
         */
        $("#reconfigureAct").SimpleActionButton({
            onPreAction: function () {
                const dfObj = new $.Deferred();
                saveFormToEndpoint("/api/ids/settings/set", 'frm_GeneralSettings', function () { dfObj.resolve(); }, true, function () { dfObj.reject(); });
                return dfObj;
            }
        });

        /**
         * update (userdefined) rules
         */
        $("#reloadRulesAct, #reloadUserRulesAct").each(function () {
            $(this).SimpleActionButton();
        });

        /**
         * update rule definitions
         */
        $("#updateRulesAct").SimpleActionButton({
            onPreAction: function () {
                const dfObj = new $.Deferred();
                const settings = {};
                $(".rulesetprop").each(function(){
                    settings[$(this).data('id')] = $(this).val();
                });
                if (Object.keys(settings).length === 0) {
                    return dfObj.resolve();
                }
                ajaxCall("/api/ids/settings/set_rulesetproperties", {'properties': settings}, function(data, status) {
                    if (status === 'success' && data && data['result'] === 'saved') {
                        dfObj.resolve();
                    } else {
                        dfObj.reject();
                    }
                });
                return dfObj;
            }
        });

        /**
         * link query alerts button.
         */
        $("#actQueryAlerts").click(function(){
            $('#grid-alerts').bootgrid('reload');
        });
        $("#inputSearchAlerts").keypress(function (e) {
            if (e.which == 13) {
                $("#actQueryAlerts").click();
            }
        });

        /**
         * Initialize
         */
        // fetch interface mappings on load
        ajaxGet('/api/diagnostics/interface/get_interface_names', {}, function(data, status) {
            interface_descriptions = data;
        });

        updateServiceControlUI('ids');

        // update history on tab state and implement navigation
        if (window.location.hash != "") {
            $('a[href="' + window.location.hash + '"]').click();
        } else {
            $('a[href="#settings"]').click();
        }

        $('.nav-tabs a').on('shown.bs.tab', function (e) {
            history.pushState(null, null, e.target.hash);
        });

        ajaxGet('/api/ids/settings/check_policy_rule', {}, function(data, status) {
            if (data.status === 'warning') {
                $("#policyRuleMessage").html(data.message);
                $("#policyRuleMessage").show();
            }
        });
        // delete selected alert log
        $("#actDeleteLog").click(function(){
            var selected_log = $("#alert-logfile > option:selected");
            BootstrapDialog.show({
                type:BootstrapDialog.TYPE_DANGER,
                title: '{{ lang._('Remove log file:') }} ' + ' ' + selected_log.html(),
                message: '{{ lang._('Removing this file will cleanup disk space, but cannot be undone.') }}',
                buttons: [{
                    icon: 'fa fa-trash-o',
                    label: '{{ lang._('Yes') }}',
                    cssClass: 'btn-primary',
                    action: function(dlg){
                        ajaxCall("/api/ids/service/drop_alert_log/", {filename: selected_log.data('filename')}, function(data,status){
                            $('#alert-logfile option').prop('selected', false);
                            updateAlertLogs();
                            $('#grid-alerts').bootgrid('reload');
                        });
                        dlg.close();
                    }
                }, {
                    label: '{{ lang._('Close') }}',
                    action: function(dlg){
                        dlg.close();
                    }
                }]
            });

        });
    });


</script>
<div id="policyRuleMessage" class="alert alert-warning" style="display: none" role="alert">

</div>
<ul class="nav nav-tabs" data-tabs="tabs" id="maintabs">
    <li><a data-toggle="tab" href="#settings" id="settings_tab">{{ lang._('Settings') }}</a></li>
    <li><a data-toggle="tab" href="#download_settings" id="download_settings_tab">{{ lang._('Download') }}</a></li>
    <li><a data-toggle="tab" href="#rules" id="rule_tab">{{ lang._('Rules') }}</a></li>
    <li><a data-toggle="tab" href="#userrules" id="userrules_tab">{{ lang._('User defined') }}</a></li>
    <li><a data-toggle="tab" href="#alerts" id="alert_tab">{{ lang._('Alerts') }}</a></li>
    <li><a href="" id="scheduled_updates" style="display:none">{{ lang._('Schedule') }}</a></li>
</ul>
<div class="tab-content content-box">
    <div id="settings" class="tab-pane fade in">
        {{ partial("layout_partials/base_form",['fields':formGeneralSettings,'id':'frm_GeneralSettings'])}}
        {{ partial('layout_partials/base_apply_button', {
            'data_endpoint': '/api/ids/service/reconfigure',
            'data_apply_scope': 'ids-settings',
            'data_error_title': lang._('Error reconfiguring IDS'),
            'data_service_widget': 'ids'
        }) }}
    </div>
    <div id="download_settings" class="tab-pane fade in">
        <div id="rulesetTokenMessage" class="alert alert-warning" style="display: none; margin: 10px;" role="alert"></div>
        <div id="grid-rule-files-settings-container" class="table-responsive" style="display: none;">
            <table id="grid-rule-files-settings" class="table table-striped table-condensed" style="table-layout: fixed; width: 100%; margin-bottom: 0;">
                <colgroup>
                    <col style="width: 25%;" />
                    <col style="width: 75%;" />
                </colgroup>
                <thead style="cursor: pointer;">
                    <tr>
                        <th colspan="2">
                            <div style="padding-bottom: 5px; padding-top: 5px; font-size: 16px;">
                                <i class="fa fa-angle-right" aria-hidden="true"></i>
                                &nbsp;
                                <b>{{ lang._('Tokens') }}</b>
                            </div>
                        </th>
                    </tr>
                </thead>
                <tbody class="collapsible" style="display: none;">
                </tbody>
            </table>
        </div>
        <table id="grid-rule-files" class="table table-condensed table-hover table-striped table-responsive">
            <thead>
                <tr>
                    <th data-column-id="enabled" data-width="100" data-type="boolean" data-formatter="rowtoggle">{{ lang._('Enabled') }}</th>
                    <th data-column-id="description" data-type="string">{{ lang._('Ruleset') }}</th>
                    <th data-column-id="filename" data-type="string" data-visible="false" data-identifier="true">{{ lang._('Filename') }}</th>
                    <th data-column-id="modified_local" data-formatter="rulets">{{ lang._('Last updated') }}</th>
                    <th data-column-id="documentation_url" data-width="80" data-type="string" data-formatter="rulesetlink" data-sortable="false">{{ lang._('Source') }}</th>
                </tr>
            </thead>
            <tbody>
            </tbody>
        </table>
        {{ partial('layout_partials/base_apply_button', {
            'button_id': 'updateRulesAct',
            'data_endpoint': '/api/ids/service/update_rules',
            'data_apply_scope': 'ids-download',
            'data_change_message_content': 'After changing settings, please remember to apply in order to update the rulesets.',
            'data_error_title': lang._('Error reconfiguring IDS'),
            'data_service_widget': 'ids',
            'data_grid_reload': '#grid-rule-files'
        }) }}
    </div>
    <div id="rules" class="tab-pane fade in">
        <div class="bootgrid-header container-fluid">
            <div class="row">
                <div class="col-sm-12 actionBar">
                    <select id="rulemetadata" title="{{ lang._('Filters') }}" class="selectpicker" multiple=multiple data-live-search="true" data-size="10" data-width="100%">
                    </select>
                </div>
            </div>
        </div>

        <!-- tab page "installed rules" -->
        <table id="grid-installedrules" class="table table-condensed table-hover table-striped table-responsive" data-editDialog="DialogRule">
            <thead>
            <tr>
                <th data-column-id="sid" data-type="numeric" data-visible="true" data-identifier="true" data-width="6em">{{ lang._('sid') }}</th>
                <th data-column-id="action" data-type="string">{{ lang._('Action') }}</th>
                <th data-column-id="source" data-type="string">{{ lang._('Source') }}</th>
                <th data-column-id="classtype" data-type="string">{{ lang._('ClassType') }}</th>
                <th data-column-id="msg" data-type="string">{{ lang._('Message') }}</th>
                <th data-column-id="enabled" data-formatter="rowtoggle" data-sortable="false" data-width="10em">{{ lang._('Info / Enabled') }}</th>
            </tr>
            </thead>
            <tbody>
            </tbody>
            <tfoot>
            <tr>
                <td>
                    <button title="{{ lang._('Alert selected') }}" id="alertSelectedRules" data-toggle="tooltip" type="button" class="btn btn-xs btn-default"><span class="fa"></span>{{ lang._('Alert') }}</button>
                    <button title="{{ lang._('Drop selected') }}" id="dropSelectedRules" data-toggle="tooltip" type="button" class="btn btn-xs btn-default"><span class="fa"></span>{{ lang._('Drop') }}</button>
                </td>
                <td></td>
            </tr>
            </tfoot>
        </table>
        {{ partial('layout_partials/base_apply_button', {
            'button_id': 'reloadRulesAct',
            'data_endpoint': '/api/ids/service/reload_rules',
            'data_apply_scope': 'ids-rules',
            'data_error_title': lang._('Error reconfiguring IDS')
        }) }}
    </div>
    <div id="userrules" class="tab-pane fade in">
        <!-- tab page "userrules" -->
        <table id="grid-userrules" class="table table-condensed table-hover table-striped table-responsive" data-editDialog="DialogUserDefined">
            <thead>
                <tr>
                    <th data-column-id="enabled" data-formatter="rowtoggle" data-sortable="false" data-width="10em">{{ lang._('Enabled') }}</th>
                    <th data-column-id="action" data-type="string" data-sortable="true">{{ lang._('Action') }}</th>
                    <th data-column-id="description" data-type="string" data-sortable="true">{{ lang._('Description') }}</th>
                    <th data-column-id="uuid" data-type="string" data-identifier="true" data-visible="false">{{ lang._('ID') }}</th>
                    <th data-column-id="commands" data-width="7em" data-formatter="commands" data-sortable="false">{{ lang._('Commands') }}</th>
                </tr>
            </thead>
            <tbody>
            </tbody>
            <tfoot>
                <tr >
                    <td></td>
                    <td>
                        <button data-action="add" type="button" class="btn btn-xs btn-primary"><span class="fa fa-plus fa-fw"></span></button>
                        <button data-action="deleteSelected" type="button" class="btn btn-xs btn-default"><span class="fa fa-trash-o fa-fw"></span></button>
                    </td>
                </tr>
            </tfoot>
        </table>
        {{ partial('layout_partials/base_apply_button', {
            'button_id': 'reloadUserRulesAct',
            'data_endpoint': '/api/ids/service/reload_rules',
            'data_apply_scope': 'ids-rules',
            'data_error_title': lang._('Error reconfiguring IDS')
        }) }}
    </div>
    <div id="alerts" class="tab-pane fade in">
        <!-- tab page "alerts" -->
        <div id="grid-alerts-header-extra">
            <select id="alert-logfile" class="selectpicker" data-width="200px"></select>
            <span id="actDeleteLog" class="btn btn-lg fa fa-trash" style="cursor: pointer;" title="{{ lang._('Delete Alert Log') }}"></span>
            <div class="search form-group">
                <div class="input-group">
                    <input class="search-field form-control" placeholder="{{ lang._('Search') }}" type="text" id="inputSearchAlerts">
                    <span id="actQueryAlerts" class="icon input-group-addon fa fa-refresh" title="{{ lang._('Query') }}" style="cursor: pointer;"></span>
                </div>
            </div>
        </div>
        <table id="grid-alerts" class="table table-condensed table-hover table-striped table-responsive">
            <thead>
              <tr>
                  <th data-column-id="timestamp" data-type="string" data-sortable="false">{{ lang._('Timestamp') }}</th>
                  <th data-column-id="alert_sid" data-type="string" data-sortable="false"  data-width="70px">{{ lang._('SID') }}</th>
                  <th data-column-id="alert_action" data-type="string" data-sortable="false" data-width="70px">{{ lang._('Action') }}</th>
                  <th data-column-id="in_iface" data-type="string" data-formatter="interface" data-sortable="false" data-width="100px">{{ lang._('Interface') }}</th>
                  <th data-column-id="src_ip" data-type="string" data-sortable="false" data-width="150px">{{ lang._('Source') }}</th>
                  <th data-column-id="src_port" data-type="string" data-sortable="false" data-width="70px">{{ lang._('Port') }}</th>
                  <th data-column-id="dest_ip" data-type="string" data-sortable="false" data-width="150px">{{ lang._('Destination') }}</th>
                  <th data-column-id="dest_port" data-type="string" data-sortable="false" data-width="70px">{{ lang._('Port') }}</th>
                  <th data-column-id="alert" data-type="string" data-sortable="false" >{{ lang._('Alert') }}</th>
                  <th data-column-id="info" data-formatter="info" data-sortable="false" data-width="4em">{{ lang._('Info') }}</th>
              </tr>
            </thead>
            <tbody>
            </tbody>
        </table>
    </div>
</div>

{{ partial("layout_partials/base_dialog_processing") }}

{{ partial("layout_partials/base_dialog",['fields':formDialogRule,'id':'DialogRule','label':lang._('Rule details'),'hasSaveBtn':'true','msgzone_width':1])}}
{{ partial("layout_partials/base_dialog",['fields':formDialogUserDefined,'id':'DialogUserDefined','label':lang._('Rule details'),'hasSaveBtn':'true'])}}
