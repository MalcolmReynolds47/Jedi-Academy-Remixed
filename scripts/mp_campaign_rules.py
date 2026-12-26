"""Check the active host settings at real campaign milestones."""
import argparse
import re


def remix_setting(text):
    if not re.fullmatch(r'[1-9][0-9]{0,9}:(0|[1-9][0-9]{0,9}):[01]', text):
        raise argparse.ArgumentTypeError('Expected a canonical FLAGS:SEED:MODE value')
    return text


def party_items(clients, expected):
    rows = [client[2].request('campaignrules').split() for client in clients]
    assert rows and all(row == rows[0] for row in rows), rows
    tag, applied, items = rows[0]
    assert tag == 'campaignrules' and applied == (expected or '-'), (applied, expected)
    assert '1' in items and set(items) <= {'0', '1'}, items
    return items
