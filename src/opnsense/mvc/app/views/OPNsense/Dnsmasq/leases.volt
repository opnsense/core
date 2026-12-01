{#
 # Copyright (c) 2025 Deciso B.V.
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
        let selected_interfaces = [];
        $("#interface-selection").on("changed.bs.select", function (e) {
            selected_interfaces = $(this).val();
            $("#grid-leases").bootgrid('reload');
        })

        let selected_protocol = "";
        $('#protocol-selection').change(function () {
            selected_protocol = $(this).val();
            $('#grid-leases').bootgrid('reload');
        });

        $("#grid-leases").UIBootgrid({
            search:'/api/dnsmasq/leases/search/',
            options: {
                selection: false,
                multiSelect: false,
                initialSearchPhrase: getUrlHash('search'),
                requestHandler: function(request) {
                    request['selected_interfaces'] = selected_interfaces;
                    request['selected_protocol'] = selected_protocol;
                    return request;
                },
                responseHandler: function (response) {
                    if (response.interfaces !== undefined) {
                        let intfsel = $("#interface-selection > option").map(function () {
                            return $(this).val();
                        }).get();
                        for ([intf, descr] of Object.entries(response['interfaces'])) {
                            if (!intfsel.includes(intf)) {
                                $("#interface-selection").append($('<option>', {
                                    value: intf,
                                    text: descr
                                }));
                            }
                        }
                        $("#interface-selection").selectpicker('refresh');
                    }
                    return response;
                },
                formatters: {
                    "overflowformatter": function (column, row) {
                        return '<span class="overflow">' + row[column.id] + '</span><br/>'
                    },
                    "addressformatter": function (column, row) {
                        return '<span class="overflow">' + row.address + '</span><br/>'
                    },
                    "duidformatter": function (column, row) {
                        return '<span class="overflow">' + row.client_id + '</span><br/>'
                    },
                    "macformatter": function (column, row) {
                        let mac = '<span class="overflow">' + row.hwaddr + '</span>';
                        if (row.mac_info != '') {
                            mac = mac + '<br/>' + '<small class="overflow"><i>' + row.mac_info + '</i></small>';
                        }
                        return mac;
                    },
                    "timestamp": function (column, row) {
                        return moment.unix(row[column.id]).local().format('YYYY-MM-DD HH:mm:ss');
                    },
                    "reservation": function (column, row) {
                        return row.is_reserved && row.is_reserved.length > 0
                            ? "{{ lang._('static') }}"
                            : "{{ lang._('dynamic') }}";
                    },
                    "commands": function (column, row) {
                        const baseUrl = `/ui/dnsmasq/settings#hosts`;
                        const reservedBy = row.is_reserved || [];
                        let searchKey = '';
                        if (reservedBy.includes('client_id') && row.client_id) {
                            searchKey = row.client_id;
                        } else {
                            searchKey = row.hwaddr;
                        }
                        const searchUrl = `${baseUrl}&search=${encodeURIComponent(searchKey)}`;
                        const addUrlParams = {
                            ip: row.address || '',
                            ...(row.hostname && !row.hostname.includes('*')
                                ? { host: row.hostname }
                                : {}
                            )
                        };

                        // No guessing here based on IP protocol, client_id and hwaddr can both be valid for IPv4 leases,
                        // so offer one button for each identifier the lease has
                        const addIdentifiers = [
                            {
                                param: 'hwaddr',
                                value: row.hwaddr,
                                icon: 'fa-plus',
                                title: "{{ lang._('Add Reservation by MAC Address') }}"
                            },
                            {
                                param: 'client_id',
                                value: row.client_id && row.client_id.includes(':') ? row.client_id : '',
                                icon: 'fa-plus-square',
                                title: "{{ lang._('Add Reservation by Client ID') }}"
                            }
                        ].filter((identifier) => identifier.value);

                        let reservationBtns;

                        if (row.is_reserved && row.is_reserved.length > 0) {
                            reservationBtns = [$(`
                                <button type="button" class="btn btn-xs" data-toggle="tooltip"
                                    title="{{ lang._('Find Reservation') }}">
                                    <i class="fa fa-fw fa-search"></i>
                                </button>
                            `).on('click', function () {
                                window.location.href = searchUrl;
                            })];
                        } else {
                            reservationBtns = addIdentifiers.map(function (identifier) {
                                const addUrl = `${baseUrl}?${new URLSearchParams({
                                    ...addUrlParams,
                                    [identifier.param]: identifier.value
                                })}`;

                                return $(`
                                    <button type="button" class="btn btn-xs" data-toggle="tooltip"
                                        title="${identifier.title}">
                                        <i class="fa fa-fw ${identifier.icon}"></i>
                                    </button>
                                `).on('click', function () {
                                    window.location.href = addUrl;
                                });
                            });
                        }

                        return $('<div class="btn-group"></div>').append(reservationBtns)[0];
                    }
                }
            }
        });

        $("#interface-selection-wrapper").detach().insertAfter('#grid-leases-header .search');
        $("#protocol-selection-wrapper").detach().insertAfter("#interface-selection-wrapper");

        updateServiceControlUI('dnsmasq');
    });
</script>

<style>
.overflow {
    text-overflow: clip;
    white-space: normal;
    word-break: break-word;
}
</style>

<ul class="nav nav-tabs" data-tabs="tabs" id="maintabs"></ul>
<div class="tab-content content-box col-xs-12 __mb">
    <div class="btn-group" id="interface-selection-wrapper">
        <select class="selectpicker" multiple="multiple" data-live-search="true" id="interface-selection" data-width="auto" title="{{ lang._('All Interfaces') }}">
        </select>
    </div>
    <div class="btn-group" id="protocol-selection-wrapper">
        <select class="selectpicker" id="protocol-selection" data-width="auto">
            <option value="">{{ lang._('IPv4/IPv6') }}</option>
            <option value="ipv4">{{ lang._('IPv4') }}</option>
            <option value="ipv6">{{ lang._('IPv6') }}</option>
        </select>
    </div>
    <table id="grid-leases" class="table table-condensed table-hover table-striped table-responsive">
        <thead>
            <tr>
                <th data-column-id="if_descr" data-type="string">{{ lang._('Interface') }}</th>
                <th data-column-id="sort_address" data-identifier="true" data-type="string" data-formatter="addressformatter">{{ lang._('IP Address') }}</th>
                <th data-column-id="sort_hwaddr" data-type="string" data-formatter="macformatter" data-width="9em">{{ lang._('MAC Address') }}</th>
                <th data-column-id="iaid" data-type="string" data-width="9em">{{ lang._('IAID') }}</th>
                <th data-column-id="sort_client_id" data-type="string" data-formatter="duidformatter">{{ lang._('DUID') }}</th>
                <th data-column-id="expire" data-type="string" data-formatter="timestamp">{{ lang._('Expire') }}</th>
                <th data-column-id="hostname" data-type="string" data-formatter="overflowformatter">{{ lang._('Hostname') }}</th>
                <th data-column-id="lease_type" data-type="string" data-formatter="reservation" data-width="6em">{{ lang._('Lease Type') }}</th>
                <th data-column-id="commands" data-formatter="commands" data-sortable="false" data-width="6em">{{ lang._('Commands') }}</th>
            </tr>
        </thead>
        <tbody>
        </tbody>
    </table>
</div>
