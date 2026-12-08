"""MOEX daily unadjusted closing prices and CBR rates effective on trade dates."""
import csv
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path
from urllib.parse import urlencode
from urllib.request import urlopen


def main():
    root = Path(__file__).resolve().parents[1]
    raw = root / 'data' / 'raw'
    raw.mkdir(exist_ok=True)
    all_prices, sources = {}, []
    for symbol in ['SBER', 'GAZP']:
        prices, start = {}, 0
        while True:
            query = urlencode({'from': '2023-01-01', 'till': '2025-12-31',
                               'interval': 24, 'start': start})
            url = ('http://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/'
                   'securities/' + symbol + '/candles.json?' + query)
            payload = urlopen(url, timeout=60).read()
            body = json.loads(payload)['candles']
            records = [dict(zip(body['columns'], row)) for row in body['data']]
            if not records:
                break
            filename = 'moex_' + symbol.lower() + '_' + str(start) + '.json'
            (raw / filename).write_bytes(payload)
            sources.append({'symbol': symbol, 'url': url, 'file': filename,
                            'sha256': hashlib.sha256(payload).hexdigest()})
            for record in records:
                date = record['begin'][:10]
                if date in prices or not (record['close'] > 0):
                    raise ValueError('Invalid or duplicate stock price')
                prices[date] = record['close']
            start += len(records)
        if len(prices) < 500:
            raise ValueError('Incomplete stock history: ' + symbol)
        all_prices[symbol] = prices
    fx = list(csv.DictReader((root / 'data' / 'cbr_fx_2023_2025.csv').open()))
    dates = sorted(set(all_prices['SBER']) & set(all_prices['GAZP']))
    path = root / 'data' / 'moex_stocks_fx_2023_2025.csv'
    count, index = 0, -1
    with path.open('w', encoding='utf-8', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['date', 'RUB_USD', 'USD_USD', 'EUR_USD', 'SBER_RUB', 'GAZP_RUB'])
        for date in dates:
            while index + 1 < len(fx) and fx[index + 1]['date'] <= date:
                index += 1
            if index < 0:
                continue
            row = fx[index]
            writer.writerow([date, row['RUB_USD'], '1', row['EUR_USD'],
                             all_prices['SBER'][date], all_prices['GAZP'][date]])
            count += 1
    metadata = {'retrieved_utc': datetime.now(timezone.utc).isoformat(),
                'source': 'MOEX ISS daily candles, TQBR, close, unadjusted RUB prices',
                'fx_alignment': 'CBR effective date <= stock trade date (as-of, never future)',
                'rows': count, 'sources': sources,
                'csv_sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
    (root / 'data' / 'stock_sources.json').write_text(
        json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
    print('Saved', count, 'aligned stock observations')


if __name__ == '__main__':
    main()
