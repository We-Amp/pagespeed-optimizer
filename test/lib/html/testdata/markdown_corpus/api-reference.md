---
title: Create a shipment – Parcelpoint API
description: POST /v2/shipments creates a shipment and returns its label URL.
---

# POST /v2/shipments

Creates a shipment. The label is generated asynchronously; poll the `label_url` until it returns 200.

## Body parameters

| Name | Type | Required | Description |
| --- | --- | --- | --- |
| `to_address` | object | yes | Recipient address. |
| `weight_g` | integer | yes | Parcel weight in grams, 1 to 30000. |
| `service` | string | no | One of `standard` \| `express`. Defaults to standard. |

## Example request

```bash
curl https://api.example.test/v2/shipments \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"weight_g": 1200, "service": "express"}'
```

## Example response

````json
{
  "id": "shp_81x",
  "status": "pending",
  "note": "use ``` fences | or pipes freely"
}
````

## Errors

| Code | Meaning |
| --- | --- |
| 400 | A required parameter is missing. |
| 422 | The address could not be validated. |
