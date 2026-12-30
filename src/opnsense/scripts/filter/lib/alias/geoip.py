"""
    Copyright (c) 2016-2025 Ad Schellevis <ad@opnsense.org>
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice,
     this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright
     notice, this list of conditions and the following disclaimer in the
     documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
    AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
    AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
    OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGE.
"""
import csv
import datetime
import gzip
import tempfile
import os
import ipaddress
import time
import ujson
import requests
import zipfile
import syslog
from hashlib import md5
from email.message import EmailMessage
from configparser import ConfigParser
from .base import BaseContentParser


class GEOIP(BaseContentParser):
    _updater_conf = '/usr/local/etc/filter_geoip.conf'
    _stats_output = '/usr/local/share/GeoIP/alias.stats'
    _target_dir = '/usr/local/share/GeoIP/alias'
    _src_hash_file = '/usr/local/share/GeoIP/alias._source_hash.md5'

    @classmethod
    def process_zip(cls, tmp_stream, result):
        # zip file, usually MaxMind
        try:
            with zipfile.ZipFile(tmp_stream, mode='r', compression=zipfile.ZIP_DEFLATED) as zf:
                # fetch zip file contents
                file_handles = dict()
                for item in zf.infolist():
                    if item.file_size > 0:
                        filename = os.path.basename(item.filename)
                        file_handles[filename] = item
                        if filename.lower().find('locations-en.csv') > -1:
                            result['locations_filename'] = filename
                        elif filename.lower().find('ipv4.csv') > -1:
                            result['address_sources']['IPv4'] = filename
                        elif filename.lower().find('ipv6.csv') > -1:
                            result['address_sources']['IPv6'] = filename
                # IP2Location LITE DB1 CSV archives hold one file per protocol instead of location definitions
                ip2location_sources = dict()
                for filename in file_handles:
                    if filename.upper() == 'IP2LOCATION-LITE-DB1.CSV':
                        ip2location_sources['IPv4'] = filename
                    elif filename.upper() == 'IP2LOCATION-LITE-DB1.IPV6.CSV':
                        ip2location_sources['IPv6'] = filename
                if result['locations_filename'] is None and len(ip2location_sources) > 0:
                    cls.process_ip2location(zf, file_handles, ip2location_sources, result)
                # only process geo ip data when archive contains country definitions
                elif result['locations_filename'] is not None:
                    dt = datetime.datetime(*file_handles[result['locations_filename']].date_time).isoformat()
                    result['timestamp'] = dt
                    country_codes = dict()
                    # parse geoname_id to country code map
                    locations = zf.open(file_handles[result['locations_filename']]).read()
                    for line in locations.decode().split('\n'):
                        parts = line.split(',')
                        if len(parts) > 4 and parts[0].isdigit():
                            if len(parts[4]) == 2 and parts[4].isalnum():
                                country_codes[parts[0]] = parts[4]
                            elif parts[2] == 'EU':
                                country_codes[parts[0]] = parts[2]
                    # process all details into files per country / protocol
                    for proto in ['IPv4', 'IPv6']:
                        if result['address_sources'][proto] is not None:
                            output_handles = dict()
                            country_blocks = zf.open(file_handles[result['address_sources'][proto]]).read()
                            for line in country_blocks.decode().split('\n'):
                                parts = line.split(',')
                                if len(parts) > 1 and parts[1] in country_codes:
                                    country_code = country_codes[parts[1]]
                                    if country_code not in output_handles:
                                        output_handles[country_code] = open(
                                            '%s/%s-%s'%(cls._target_dir, country_code,proto), 'w'
                                        )
                                        result['file_count'] += 1
                                    output_handles[country_code].write("%s\n" % parts[0])
                                    result['address_count'] += 1
                            for country_code in output_handles:
                                output_handles[country_code].close()
        except zipfile.BadZipFile as e:
            syslog.syslog(syslog.LOG_ERR, 'geoip update failed : %s' % e)


    @classmethod
    def process_ip2location(cls, zf, file_handles, sources, result):
        # IP2Location LITE DB1 CSV: "ip_from","ip_to","country_code","country_name", ranges as integers
        timestamps = list()
        for proto in sources:
            timestamps.append(datetime.datetime(*file_handles[sources[proto]].date_time))
        result['timestamp'] = max(timestamps).isoformat()
        for proto in sources:
            cls.process_ip2location_csv(zf.open(file_handles[sources[proto]]), proto, result)
        # IPv4 and IPv6 are published as separate archives, fetch the other one from the same source
        missing = [proto for proto in ['IPv4', 'IPv6'] if proto not in sources]
        if len(missing) == 1:
            sibling_url = cls._ip2location_sibling_url(cls._source_url(), missing[0])
            if sibling_url is not None:
                with tempfile.NamedTemporaryFile() as tmp_stream:
                    try:
                        r = requests.get(sibling_url)
                        if r.status_code == 200:
                            tmp_stream.write(r.content)
                            tmp_stream.seek(0)
                            with zipfile.ZipFile(tmp_stream, mode='r') as sibling_zf:
                                for item in sibling_zf.infolist():
                                    filename = os.path.basename(item.filename)
                                    if item.file_size > 0 and filename.upper() == (
                                        'IP2LOCATION-LITE-DB1.CSV' if missing[0] == 'IPv4'
                                        else 'IP2LOCATION-LITE-DB1.IPV6.CSV'
                                    ):
                                        cls.process_ip2location_csv(sibling_zf.open(item), missing[0], result)
                        else:
                            syslog.syslog(syslog.LOG_ERR,
                                          'geoip update failed : %s [http_code: %s]' % (
                                              r.text.replace('\n', ''), r.status_code
                                          ))
                    except Exception as e:
                        syslog.syslog(syslog.LOG_ERR, 'geoip update failed : %s' % e)

    @classmethod
    def process_ip2location_csv(cls, csv_handle, proto, result):
        output_handles = dict()
        version = 4 if proto == 'IPv4' else 6
        for record in csv.reader(csv_handle.read().decode().splitlines()):
            if len(record) < 3 or not record[0].isdigit() or not record[1].isdigit():
                continue
            country_code = record[2].strip()
            if len(country_code) != 2 or not country_code.isalnum():
                # unassigned ranges use "-"
                continue
            if version == 4:
                start = ipaddress.IPv4Address(int(record[0]))
                end = ipaddress.IPv4Address(int(record[1]))
            else:
                start = ipaddress.IPv6Address(int(record[0]))
                end = ipaddress.IPv6Address(int(record[1]))
            if start.version != version or end.version != version or start > end:
                continue
            if country_code not in output_handles:
                output_handles[country_code] = open(
                    '%s/%s-%s' % (cls._target_dir, country_code, proto), 'w'
                )
                result['file_count'] += 1
            for network in ipaddress.summarize_address_range(start, end):
                output_handles[country_code].write("%s\n" % network)
                result['address_count'] += 1
        for country_code in output_handles:
            output_handles[country_code].close()

    @classmethod
    def _ip2location_sibling_url(cls, url, proto):
        """return the download URL of the other protocol for known IP2Location LITE DB1 CSV sources"""
        if not url:
            return None
        if proto == 'IPv6':
            pairs = [
                ('IP2LOCATION-LITE-DB1.CSV.ZIP', 'IP2LOCATION-LITE-DB1.IPV6.CSV.ZIP'),
                ('file=DB1LITECSV', 'file=DB1LITECSVIPV6'),
            ]
        else:
            pairs = [
                ('IP2LOCATION-LITE-DB1.IPV6.CSV.ZIP', 'IP2LOCATION-LITE-DB1.CSV.ZIP'),
                ('file=DB1LITECSVIPV6', 'file=DB1LITECSV'),
            ]
        for src, dst in pairs:
            idx = url.upper().find(src.upper())
            if idx > -1:
                # the token download uses file=DB1LITECSV as a prefix of file=DB1LITECSVIPV6
                tail = url[idx + len(src):idx + len(src) + 4].upper()
                if src == 'file=DB1LITECSV' and tail == 'IPV6':
                    continue
                return url[:idx] + dst + url[idx + len(src):]
        return None


    @classmethod
    def process_gzip(cls, tmp_stream, result):
        # gzip file, usually ipinfo
        try:
            with gzip.open(tmp_stream,'rt') as f:
                output_handles = dict()
                network_field = None
                country_field = None
                for idx, record in enumerate(csv.reader(f, delimiter=',', quotechar='"')):
                    if idx == 0:
                        network_field = record.index('network') if 'network' in record else None
                        country_field = record.index('country_code') if 'country_code' in record else None
                        result['timestamp'] = datetime.datetime.now().isoformat()
                    elif network_field is None or country_field is None:
                        syslog.syslog(syslog.LOG_ERR, 'geoip update unknown gzip format')
                        break
                    elif len(record[country_field]) == 2 and record[country_field].isalnum():
                        country_code = record[country_field]
                        proto = 'IPv6' if record[network_field].find(':') > 0 else 'IPv4'
                        this_handle = "%s-%s" % (country_code, proto)
                        if this_handle not in output_handles:
                            output_handles[this_handle] = open('%s/%s'%(cls._target_dir, this_handle), 'w')
                            result['file_count'] += 1
                        output_handles[this_handle].write("%s\n" % record[network_field])
                        result['address_count'] += 1
                for country_code in output_handles:
                    output_handles[country_code].close()
        except gzip.BadGzipFile as e:
            syslog.syslog(syslog.LOG_ERR, 'geoip update failed : %s' % e)


    @classmethod
    def _source_url(cls):
        url = None
        if os.path.exists(cls._updater_conf):
            cnf = ConfigParser(interpolation=None)
            cnf.read(cls._updater_conf)
            if cnf.has_section('settings') and cnf.has_option('settings', 'url'):
                url = cnf.get('settings', 'url').strip()
        return url

    @classmethod
    def _source_hash(cls):
        uri = cls._source_url()
        if uri:
            return md5(uri.encode()).hexdigest()

    @classmethod
    def _update(cls):
        url = cls._source_url()
        if not os.path.exists(cls._target_dir):
            os.makedirs(cls._target_dir)
        result = {
            'address_count': 0 ,
            'file_count': 0,
            'timestamp': None,
            'locations_filename': None,
            'address_sources': {'IPv4': None, 'IPv6': None}
        }
        if url is not None and url.lower().startswith('http'):
            # flush data from remote url to temp file and unpack from there
            with tempfile.NamedTemporaryFile() as tmp_stream:
                try:
                    r = requests.get(url)
                except Exception as e:
                    syslog.syslog(syslog.LOG_ERR, 'geoip update failed : %s' % e)
                    return result
                if r.status_code == 200:
                    msg = EmailMessage()
                    msg["Content-Disposition"] = r.headers.get("Content-Disposition", '')
                    filename = msg.get_filename()
                    tmp_stream.write(r.content)
                    tmp_stream.seek(0)
                    if not filename or filename.lower().endswith('.zip'):
                        syslog.syslog(syslog.LOG_NOTICE, 'found .zip format, process')
                        cls.process_zip(tmp_stream, result)
                    elif filename.endswith('.gz'):
                        syslog.syslog(syslog.LOG_NOTICE, 'found .gz format, process')
                        cls.process_gzip(tmp_stream, result)
                    # dump location hash (detect changes in geoIP source selection)
                    open(cls._src_hash_file, 'w').write(cls._source_hash())
                else:
                    syslog.syslog(syslog.LOG_ERR,
                                  'geoip update failed : %s [http_code: %s]' % (r.text.replace('\n', ''), r.status_code)
                    )

        open(cls._stats_output,'w').write(ujson.dumps(result))
        return result

    def __init__(self, proto='IPv4', **kwargs):
        super().__init__(**kwargs)
        self._proto = proto.split(',')

    def download(self):
        return self._update()

    def source_changed(self):
        if os.path.isfile(self._src_hash_file):
            return open(self._src_hash_file).read() != self._source_hash()
        return True

    def iter_addresses(self, country):
        do_update = True
        if os.path.isfile('%s/NL-IPv4' % self._target_dir):
            fstat = os.stat('%s/NL-IPv4' % self._target_dir)
            if (time.time() - fstat.st_mtime) < (86400 - 90) and fstat.st_size > 1024 and not self.source_changed():
                do_update = False
        if do_update:
            syslog.syslog(
                syslog.LOG_NOTICE,
                'geoip updated (files: %(file_count)d lines: %(address_count)d)' % self._update()
            )

        for proto in self._proto:
            geoip_filename = "%s/%s-%s" % ( self._target_dir, country, proto)
            if os.path.isfile(geoip_filename):
                with open(geoip_filename) as f_in:
                    for address in f_in:
                        try:
                            ipaddress.ip_network(address.strip(), strict=False)
                            yield address.strip()
                        except (ipaddress.AddressValueError, ValueError):
                            pass
