<section class="grid-bottom-reserve __mt">
    <div class="alert content-box" style="display: flex; align-items: center; margin-bottom: 0;">
        <button class="btn btn-primary __mr" id="{{ button_id|default('reconfigureAct') }}"
            data-endpoint="{{ data_endpoint }}"
            data-label="{{ lang._(data_label|default('Apply')) }}"
            data-error-title="{{ lang._(data_error_title|default('Error reconfiguring service.')) }}"
{% if data_service_widget is defined %}
            data-service-widget="{{ data_service_widget }}"
{% endif %}
{% if data_grid_reload is defined %}
            data-grid-reload="{{ data_grid_reload }}"
{% endif %}
{% if data_exclude_scope is defined %}
            data-exclude-scope="{{ data_exclude_scope }}"
{% endif %}
{% if data_apply_scope is defined %}
            data-apply-scope="{{ data_apply_scope }}"
{% endif %}
            type="button">
        </button>
        <div class="change_message_base_form" style="display: none">
            {{ lang._(data_change_message_content | default('After changing settings, please remember to apply them.')) }}
        </div>
    </div>
</section>
