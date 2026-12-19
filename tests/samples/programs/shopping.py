prices = {"apple": 3, "bread": 4, "cheese": 9}
basket = ["bread", "kiwi", "cheese", "apple", "apple"]
total = 0
for item in basket:
    if item not in prices:
        print("No price for", item); continue
    total += prices[item]
    if total > 15: break
print("Total:", total)
