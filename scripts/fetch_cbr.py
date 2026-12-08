"""Download the CBR snapshot and normalize all currency prices to USD (stdlib only)."""

import csv
import hashlib
import json
from datetime import datetime, timezone
from decimal import Decimal
from pathlib import Path
from urllib.request import urlopen
from urllib.parse import urlencode
import xml.etree.ElementTree as ET


def main():
    root = Path(__file__).resolve().parents[1]
    raw_dir = root / "data" / "raw"
    raw_dir.mkdir(parents=True, exist_ok=True)
    series = {}
    sources = []
    for currency, code in [("USD", "R01235"), ("EUR", "R01239")]:
        query = urlencode({"date_req1": "01/01/2023", "date_req2": "31/12/2025",
                           "VAL_NM_RQ": code})
        url = "https://www.cbr.ru/scripts/XML_dynamic.asp?" + query
        payload = urlopen(url, timeout=60).read()
        tree = ET.fromstring(payload)
        if tree.tag != "ValCurs" or tree.attrib.get("ID") != code:
            raise ValueError("Unexpected CBR response for " + currency)
        path = raw_dir / ("cbr_" + currency.lower() + "_2023_2025.xml")
        path.write_bytes(payload)
        prices = {}
        for record in tree.findall("Record"):
            date = datetime.strptime(record.attrib["Date"], "%d.%m.%Y").date().isoformat()
            price = Decimal(record.findtext("Value").replace(",", "."))
            nominal = Decimal(record.findtext("Nominal").replace(",", "."))
            if price <= 0 or nominal <= 0 or date in prices:
                raise ValueError("Invalid CBR observation: " + date)
            prices[date] = price / nominal
        if len(prices) < 500:
            raise ValueError("Incomplete CBR history")
        series[currency] = prices
        sources.append({"currency": currency, "url": url, "records": len(prices),
                        "sha256": hashlib.sha256(payload).hexdigest()})
    if series["USD"].keys() != series["EUR"].keys():
        raise ValueError("CBR currency dates do not match; no implicit filling allowed")
    output = root / "data" / "cbr_fx_2023_2025.csv"
    with output.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["date", "RUB_USD", "USD_USD", "EUR_USD"])
        for date in sorted(series["USD"]):
            usd_rub = series["USD"][date]
            writer.writerow([date, format(1 / usd_rub, ".17g"), "1",
                             format(series["EUR"][date] / usd_rub, ".17g")])
    metadata = {"retrieved_utc": datetime.now(timezone.utc).isoformat(),
                "source": "Bank of Russia official exchange rates (not executable market quotes)",
                "sources": sources, "csv_sha256": hashlib.sha256(output.read_bytes()).hexdigest()}
    (root / "data" / "sources.json").write_text(
        json.dumps(metadata, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("Saved", len(series["USD"]), "observations to", output)


if __name__ == "__main__":
    main()
