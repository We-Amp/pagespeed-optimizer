---
title: Quickstart — tidewater 2.4 documentation
---

# Quickstart[¶](#quickstart)

tidewater reads tide tables and predicts high water for any station in the bundled catalogue.

## Installation[¶](#installation)

```
$ pip install tidewater
```

Note

Python 3.10 or newer is required.

## First prediction[¶](#first-prediction)

| 1 2 3 | import tidewater station = tidewater.station("harbour-east") print(station.next_high()) |
| --- | --- |

tidewater.station(*name*)[¶](#tidewater.station)

Return the station with the given catalogue name.
