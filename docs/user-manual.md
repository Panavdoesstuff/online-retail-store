# User manual

Open <http://localhost:8080>. If the page doesn't load, see the [installation guide](installation.md).

## For customers

### Create an account

1. Click **Sign up**.
2. Enter your name, email and a password of at least 8 characters.
3. Click **Create account**. You are logged in straight away.

### Find products and fill the cart

Use the search box and the category list on the **Shop** page. Choose a quantity and click **Add to cart**.

![Shop page](images/shop.png)

On the **Cart** page, change a quantity and click **Update**, or click **Remove**.

![Cart page](images/cart.png)

### Pay

1. Click **Go to checkout**.
2. Enter the delivery name, phone number and address.
3. Leave the test card that is already filled in, and click **Pay**.

**Payments are simulated. Never type a real card number.** The store accepts only these two:

| Card | Result |
|---|---|
| `4242 4242 4242 4242` | Approved |
| `4000 0000 0000 0002` | Declined. The order is cancelled |

![Checkout page](images/checkout.png)

### Track an order

The order page opens after you pay. The payment takes about 2 seconds, so click **Refresh** to see the result. You can
open any order later from **My orders**.

![Order tracking](images/tracking.png)

| Status | Meaning |
|---|---|
| Placed | The order is saved and the payment is being processed |
| Confirmed | The payment was approved |
| Shipped | The order is with the courier |
| Delivered | The order has arrived |
| Cancelled | The payment was declined, or the store cancelled the order |

## For admins

Log in with the `ADMIN_EMAIL` and `ADMIN_PASSWORD` from the `.env` file in the project folder.

### Dashboard

Shows total revenue, today's revenue, orders to ship, the value of your stock, sales for the last 14 days, best
sellers and products that are running low.

![Dashboard](images/dashboard.png)

### Products

- **Add:** click **Add a product**, fill in the form and click **Save**.
- **Edit:** click the product's name.
- **Change stock:** in the edit form, enter how many to add, or a negative number to remove. For example, `10` adds
  ten and `-5` removes five.
- **Delete:** click **Delete** next to the product. This happens at once. Old orders keep the product's details.

![Product list](images/products.png)

![Edit product form](images/edit-product.png)

### Orders

Open **Orders**, filter by status if you need to, and click an order number.

| Order status | What you can do |
|---|---|
| Confirmed | **Mark as shipped**, or **Cancel and refund** |
| Shipped | **Mark as delivered** |
| Placed, Delivered or Cancelled | Nothing to do |

Cancelling puts the items back into stock.

### Customers and activity

**Customers** lists each customer with their number of orders and total spent. **Activity** shows the latest events
from the website and the order processor, with the process ID of each one.

![Activity page](images/activity.png)

## Common problems

| Problem | What to do |
|---|---|
| "Too many wrong passwords" | Wait 5 minutes, then try again |
| "There isn't enough stock for that quantity" | Choose a smaller quantity |
| "Your cart or a price changed" | Check the new total, then pay again |
| "Form expired" | Go back, reload the page and try again |
| An order stays on "Placed" | The order processor may be stopped. See the [installation guide](installation.md#problems) |
