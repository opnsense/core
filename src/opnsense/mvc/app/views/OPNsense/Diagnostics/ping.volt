{#
 # Copyright (c) 2023 Deciso B.V.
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
 # THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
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

<script>
    $( document ).ready(function() {
        var data_get_map = {'frm_PingSettings':"/api/diagnostics/ping/get"};
        mapDataToFormUI(data_get_map).done(function(data){
            formatTokenizersUI();
            $('.selectpicker').selectpicker('refresh');
        });

        const batchApiCalls = async (ids, endpoint) => {
            for (let i = 0; i < ids.length; i += 40) {
                const batch = ids.slice(i, i + 40);
                try {
                    await $.ajax({
                    type: 'POST',
                        url: endpoint + batch.join(),
                    });
                } catch (error) {
                    console.error('Ping batch failed:', batch, error);
                }
            }
        };

        $('a[data-toggle="tab"]').on('shown.bs.tab', function (e) {
            if (e.target.id == 'ping_jobs_tab') {
                if (!$("#grid-jobs").hasClass('tabulator')) {
                    let grid_jobs = $("#grid-jobs").UIBootgrid({
                        search:'/api/diagnostics/ping/search_jobs',
                        del:'/api/diagnostics/ping/remove/',
                        datakey: 'id',
                        options:{
                            formatters: {
                                "commands": function (column, row) {
                                    let btns = [];
                                    btns.push('<button type="button" data-toggle="tooltip" class="btn btn-xs btn-default command-remove" title="{{ lang._('remove') }}" data-row-id="' + row.id + '"><span class="fa fa-fw fa-remove"></span></button> ');
                                    if (row.status === 'stopped') {
                                        btns.push('<button type="button" data-toggle="tooltip" class="btn btn-xs btn-default command-start" title="{{ lang._('(re)start') }}" data-row-id="' + row.id + '"><span class="fa fa-fw fa-play"></span></button> ');
                                    } else if (row.status === 'running') {
                                        btns.push('<button type="button" data-toggle="tooltip" class="btn btn-xs btn-default command-stop" title="{{ lang._('stop') }}" data-row-id="' + row.id + '"><span class="fa fa-fw fa-stop"></span></button> ');
                                    }
                                    return btns.join("");
                                },
                                "status": function (column, row) {
                                    if (row.status == 'running') {
                                        return '<i class="fa fa-fw fa-spinner fa-pulse"></i>';
                                    } else {
                                        return '<i class="fa fa-fw fa-stop-circle-o"></i>';
                                    }
                                }
                            }
                        },
                        commands:{
                            startbatch:{
                                method: function(event) {
                                    event.stopPropagation();
                                    const bootgrid = grid_jobs.data('UIBootgrid');
                                    const rows = bootgrid.table.getSelectedData();
                                    if (!rows.length) return;
                                    const ids = rows.map(row => row.id);
                                    batchApiCalls(ids, '/api/diagnostics/ping/start/')
                                        .then(() => grid_jobs.bootgrid('reload'));
                                },
                                title: "{{ lang._('Start Selected') }}",
                                classname: 'fa fa-fw fa-play',
                                sequence: 100,
                                footer: true,
                                primary: true,
                            },
                            stopbatch:{
                                method: function(event) {
                                    event.stopPropagation();
                                    const bootgrid = grid_jobs.data('UIBootgrid');
                                    const rows = bootgrid.table.getSelectedData();
                                    if (!rows.length) return;
                                    const ids = rows.map(row => row.id);
                                    batchApiCalls(ids, '/api/diagnostics/ping/stop/')
                                        .then(() => grid_jobs.bootgrid('reload'));
                                },
                                title: "{{ lang._('Stop Selected') }}",
                                classname: 'fa fa-fw fa-stop',
                                sequence: 200,
                                footer: true,
                                primary: true,
                            },
                        },
                    });
                    grid_jobs.on('loaded.rs.jquery.bootgrid', function() {
                        $(".command-start").click(function(){
                            let id = $(this).data('row-id');
                            ajaxCall("/api/diagnostics/ping/start/" + id, {}, function(){
                                $("#grid-jobs").bootgrid("reload");
                            });
                        });
                        $(".command-stop").click(function(){
                            let id = $(this).data('row-id');
                            ajaxCall("/api/diagnostics/ping/stop/" + id, {}, function(){
                                $("#grid-jobs").bootgrid("reload");
                            });
                        });
                        $(".command-remove").click(function(){
                            let id = $(this).data('row-id');
                            ajaxCall("/api/diagnostics/ping/remove/" + id, {}, function(){
                                $("#grid-jobs").bootgrid("reload");
                            });
                        });
                    });
                } else {
                    $("#grid-jobs").bootgrid("reload");
                }
            }
        });

        $("#btn_start_new").SimpleActionButton({
            onPreAction: function() {
                const dfObj = new $.Deferred();
                let callb = async function (data) {
                    if (data.result && data.result === 'ok') {
                        const uuids = data.uuids;
                        const requests = batchApiCalls(uuids, '/api/diagnostics/ping/start/');
                        $("#ping_jobs_tab").click();
                        requests.then(() => $("#grid-jobs").bootgrid('reload'));
                    }
                    dfObj.reject(); /* do not execute regular data_endpoint */
                }
                saveFormToEndpoint("/api/diagnostics/ping/set", 'frm_PingSettings', callb, true, callb);
                return dfObj;
            }
        });
    });
</script>



<ul class="nav nav-tabs" data-tabs="tabs" id="maintabs">
    <li class="active"><a data-toggle="tab" href="#ping">{{ lang._('Ping') }}</a></li>
    <li><a data-toggle="tab" id="ping_jobs_tab" href="#ping_jobs">{{ lang._('Jobs') }}</a></li>
</ul>
<div class="tab-content content-box">
    <div id="ping" class="tab-pane fade in active">
      <div id="ping">
          {{ partial("layout_partials/base_form",['fields':pingForm,'id':'frm_PingSettings'])}}
          {{ partial('layout_partials/base_apply_button', {'button_id': 'btn_start_new', 'data_endpoint': '', 'data_label': lang._('Start')}) }}
      </div>
    </div>
     <div id="ping_jobs" class="tab-pane fade in">
       <table id="grid-jobs" class="table table-condensed table-hover table-striped table-responsive" data-editDialog="DialogAlias">
           <thead>
             <tr>
                 <th data-column-id="status" data-width="2em"  data-sortable="false" data-formatter="status">&nbsp;</th>
                 <th data-column-id="id" data-type="string" data-sortable="false" data-identifier="true" data-visible="false">{{ lang._('ID') }}</th>
                 <th data-column-id="description" data-type="string">{{ lang._('Description') }}</th>
                 <th data-column-id="hostname" data-type="string">{{ lang._('Hostname') }}</th>
                 <th data-column-id="source_address" data-type="string">{{ lang._('Source') }}</th>
                 <th data-column-id="send" data-width="6em" data-type="string">{{ lang._('Send') }}</th>
                 <th data-column-id="received" data-width="6em" data-type="string">{{ lang._('Received') }}</th>
                 <th data-column-id="min" data-width="6em" data-type="string">{{ lang._('Min') }}</th>
                 <th data-column-id="max" data-width="6em" data-type="string">{{ lang._('Max') }}</th>
                 <th data-column-id="avg" data-width="6em" data-type="string">{{ lang._('Avg') }}</th>
                 <th data-column-id="loss" data-width="6em" data-type="string">{{ lang._('loss') }}</th>
                 <th data-column-id="last_error" data-type="string">{{ lang._('Error') }}</th>
                 <th data-column-id="commands" data-width="15em" data-formatter="commands" data-sortable="false">{{ lang._('Commands') }}</th>
             </tr>
           </thead>
           <tbody>
           </tbody>
           <tfoot>
                <tr>
                    <td></td>
                    <td>
                        <button data-action="deleteSelected" type="button" class="btn btn-xs btn-default"><span class="fa fa-fw fa-trash-o"></span></button>
                    </td>
                </tr>
           </tfoot>
       </table>
     </div>
</div>
