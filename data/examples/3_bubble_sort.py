def bubble_sort(items):
    last = len(items) - 1
    while last > 0:
        swapped = False
        for i in range(last):
            if items[i] > items[i + 1]:
                items[i], items[i + 1] = items[i + 1], items[i]
                swapped = True
        if not swapped:
            break
        last = last - 1
    return items

print(bubble_sort([5, 2, 9, 1, 7]))
