def summarize_orders(orders, tax_rate, coupon):
    subtotal = 0
    item_count = 0
    skipped = []
    largest = None
    by_customer = {}
    for order in orders:
        if order is None:
            continue
        if order["quantity"] <= 0:
            skipped.append(order["id"])
            continue
        price = order["price"] * order["quantity"]
        if order["quantity"] >= 10:
            price = price * 0.9
        elif order["quantity"] >= 5:
            price = price * 0.95
        subtotal += price
        item_count += order["quantity"]
        if largest is None or price > largest:
            largest = price
        name = order["customer"]
        if name not in by_customer:
            by_customer[name] = 0
        by_customer[name] += price
    if item_count == 0:
        return {"total": 0, "skipped": skipped}
    discount = 0
    if coupon == "SAVE10":
        discount = subtotal * 0.10
    elif coupon == "SAVE20":
        if subtotal > 100:
            discount = subtotal * 0.20
        else:
            discount = subtotal * 0.05
    best_name = None
    best_total = 0
    for name, total in by_customer.items():
        if total > best_total:
            best_name = name
            best_total = total
    taxed = (subtotal - discount) * (1 + tax_rate)
    rounds = 0
    while taxed > 1000 and rounds < 3:
        taxed = taxed * 0.99
        rounds += 1
    average = taxed / item_count
    print("Best customer:", best_name)
    print("Largest order:", largest)
    return {"total": taxed, "average": average, "skipped": skipped}
