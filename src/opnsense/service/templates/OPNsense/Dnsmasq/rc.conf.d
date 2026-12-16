{% if not helpers.empty('dnsmasq.enable') %}
dnsmasq_enable="YES"
dnsmasq_skip="YES"
dnsmasq_flags="-k"

rc_supervise
{% else %}
dnsmasq_enable="NO"
{% endif %}
