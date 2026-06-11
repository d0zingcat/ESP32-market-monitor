from __future__ import annotations

from datetime import datetime
from typing import Optional

from pydantic import BaseModel


class Quote(BaseModel):
    symbol: str
    name: str
    price: float
    change: Optional[float] = None
    change_percent: Optional[float] = None
    open: Optional[float] = None
    high: Optional[float] = None
    low: Optional[float] = None
    volume: Optional[float] = None
    turnover: Optional[float] = None
    currency: str = ""
    source: str = ""
    market_open: Optional[bool] = None


class Weather(BaseModel):
    temp_c: Optional[float] = None
    code: Optional[int] = None
    condition: str = ""
    icon: str = ""
    city: str = ""


class MarketReport(BaseModel):
    updated_at: datetime
    source: str = "market-bridge"
    btc: Quote
    eth: Quote
    shanghai: Quote
    csi2000: Quote
    sp500: Quote
    ndx: Quote
    weather: Optional[Weather] = None
