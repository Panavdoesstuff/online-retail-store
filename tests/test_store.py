"""End-to-end tests: they use the website the way a browser does. Run ./tests/run.sh"""
import http.cookiejar
import os
import re
import subprocess
import time
import unittest
import urllib.error
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor

BASE = "http://localhost:" + os.environ["PORT"]
GOOD, DECLINED = "4242 4242 4242 4242", "4000 0000 0000 0002"


def compose(*args):
    subprocess.run(["docker", "compose", *args], check=True, capture_output=True)


class Browser:
    count = 0

    def __init__(self):
        self.jar = http.cookiejar.CookieJar()
        self.opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(self.jar))
        self.csrf = ""

    def open(self, path, data=None):
        body = urllib.parse.urlencode(data).encode() if data is not None else None
        try:
            r = self.opener.open(BASE + path, body, timeout=30)
        except urllib.error.HTTPError as e:
            r = e  # 4xx and 5xx pages are checked too
        self.status, self.url, self.text = r.status, r.url, r.read().decode()
        found = re.search(r'name="csrf" value="(\w+)"', self.text)
        if found:
            self.csrf = found[1]
        return self.text

    def post(self, path, **data):
        return self.open(path, {"csrf": self.csrf, **data})

    @classmethod
    def customer(cls, name="Test Customer"):
        b = cls()
        Browser.count += 1
        b.email = f"customer{Browser.count}@example.test"
        b.post("/register", name=name, email=b.email, password="long-enough")
        assert "Your account is ready" in b.text, b.text
        return b

    @classmethod
    def admin(cls):
        b = cls()
        b.post("/login", email=os.environ["ADMIN_EMAIL"], password=os.environ["ADMIN_PASSWORD"])
        assert "Dashboard" in b.text, b.text
        return b

    def checkout(self, card=GOOD, **extra):
        page = self.open("/checkout")
        total = re.search(r'name="total" value="(\d+)"', page)
        form = dict(total=total[1] if total else "0", name="A Person", phone="9876543210",
                    address="12 Example Street, Test City", card=card)
        self.post("/checkout", **{**form, **extra})
        found = re.search(r"/order\?id=(\d+)$", self.url)
        return found and found[1]

    def wait_for(self, order, status, seconds=25):
        end = time.time() + seconds
        while time.time() < end:
            if f'<p><span class="badge {status}">' in self.open(f"/order?id={order}"):
                return
            time.sleep(0.5)
        raise AssertionError(f"order {order} never became {status}")


class StoreTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.admin = Browser.admin()

    def product(self, name, stock, price="100.50"):
        self.admin.post("/admin/product", name=name, category="Test", description="", price=price,
                        stock=stock, low_stock=1)
        self.assertIn("Product saved", self.admin.text)
        return re.search(r'product\?id=(\d+)">' + re.escape(name) + "<", self.admin.text)[1]

    def stock(self, pid):
        return int(re.search(r"now (\d+);", self.admin.open(f"/admin/product?id={pid}"))[1])

    def test_order_from_cart_to_delivery(self):
        pid, c = self.product("Delivered thing", 10), Browser.customer()
        self.assertIn("Added to your cart", c.post("/cart/add", id=pid, quantity=3))
        self.assertIn("301.50", c.text)
        order = c.checkout()
        self.assertEqual(self.stock(pid), 7)
        c.wait_for(order, "confirmed")
        self.assertIn("cart is empty", c.open("/cart"))
        for status in ("SHIPPED", "DELIVERED"):
            self.admin.open(f"/order?id={order}")
            self.assertIn("Order status updated", self.admin.post("/admin/order/status", id=order, status=status))
        self.assertIn("Delivered to the customer", c.open(f"/order?id={order}"))
        self.assertIn("Delivered thing (3 sold)", self.admin.open("/admin"))
        self.assertIn("payment approved", self.admin.open("/admin/activity"))
        self.assertIn("nothing was changed", self.admin.post("/admin/order/status", id=order, status="CANCELLED"))

    def test_declined_payment_returns_stock(self):
        pid, c = self.product("Declined thing", 5), Browser.customer()
        c.post("/cart/add", id=pid, quantity=2)
        c.wait_for(c.checkout(DECLINED), "cancelled")
        self.assertEqual(self.stock(pid), 5)

    def test_admin_cancel_refunds_and_restocks(self):
        pid, c = self.product("Cancelled thing", 5), Browser.customer()
        c.post("/cart/add", id=pid, quantity=2)
        order = c.checkout()
        c.wait_for(order, "confirmed")
        self.admin.post("/admin/order/status", id=order, status="CANCELLED")
        self.assertIn("refunded", c.open(f"/order?id={order}"))
        self.assertEqual(self.stock(pid), 5)

    def test_last_item_is_sold_once(self):
        pid = self.product("Last one", 1)
        customers = [Browser.customer() for _ in range(8)]
        for c in customers:
            c.post("/cart/add", id=pid, quantity=1)
        with ThreadPoolExecutor(8) as pool:
            orders = list(pool.map(lambda c: c.checkout(), customers))
        self.assertEqual(sum(1 for o in orders if o), 1)
        self.assertEqual([c.status for c in customers], [200] * 8)
        self.assertEqual(self.stock(pid), 0)

    def test_orders_wait_while_orderd_is_down(self):
        pid, c = self.product("Patient thing", 9), Browser.customer()
        compose("stop", "orderd")
        try:
            c.post("/cart/add", id=pid, quantity=1)
            order = c.checkout()
            time.sleep(4)
            self.assertIn("being processed", c.open(f"/order?id={order}"))
        finally:
            compose("start", "orderd")
        c.wait_for(order, "confirmed")

    def test_access_control(self):
        pid, owner, other, visitor = self.product("Private thing", 5), Browser.customer(), Browser.customer(), Browser()
        owner.post("/cart/add", id=pid, quantity=1)
        order = owner.checkout()
        other.open(f"/order?id={order}")
        self.assertEqual(other.status, 404)
        for page in ("/admin", "/admin/products", "/admin/orders", "/admin/customers", "/admin/activity"):
            other.open(page)
            self.assertEqual(other.status, 403, page)
            visitor.open(page)
            self.assertIn("/login", visitor.url)
        other.post("/admin/order/status", id=order, status="SHIPPED")
        self.assertEqual(other.status, 403)

    def test_forms_need_the_csrf_token(self):
        c = Browser.customer()
        c.open("/cart/add", {"id": 1, "quantity": 1, "csrf": "wrong"})
        self.assertEqual(c.status, 403)

    def test_real_card_numbers_are_refused(self):
        pid, c = self.product("Card thing", 5), Browser.customer()
        c.post("/cart/add", id=pid, quantity=1)
        self.assertIsNone(c.checkout("5555 5555 5555 4444"))
        self.assertIn("never a real card", c.text)
        self.assertIsNone(c.checkout(total="1"))
        self.assertIn("price changed", c.text)
        self.assertEqual(self.stock(pid), 5)

    def test_bad_input(self):
        pid, c = self.product("Odd thing", 2), Browser.customer("<script>x</script>")
        self.assertNotIn("<script>", c.text)
        self.assertIn("&lt;script&gt;", c.text)
        self.assertIn("No products match", c.open("/?q=" + urllib.parse.quote("' OR 1=1 -- ")))
        self.assertIn("enough stock", c.post("/cart/add", id=pid, quantity=3))
        c.post("/cart/add", id=pid, quantity=-1)
        self.assertEqual(c.status, 400)
        for bad in ("/?q=%ff", "/?q=%zz", "/?q=%00"):
            c.open(bad)
            self.assertEqual(c.status, 400, bad)
        c.open("/nothing-here")
        self.assertEqual(c.status, 404)

    def test_account_locks_after_wrong_passwords(self):
        c, b = Browser.customer(), Browser()
        for _ in range(5):
            self.assertIn("Wrong email or password", b.post("/login", email=c.email, password="incorrect"))
        self.assertIn("Too many wrong passwords", b.post("/login", email=c.email, password="long-enough"))

    def test_logout_ends_the_session(self):
        c = Browser.customer()
        old = [k for k in c.jar]
        c.post("/logout")
        for k in old:
            c.jar.set_cookie(k)
        c.open("/cart")
        self.assertIn("/login", c.url)

    def test_stock_changes_and_delete(self):
        pid = self.product("Edited thing", 5)
        edit = dict(name="Edited thing", category="Test", description="", price="20", low_stock=1)
        self.admin.post(f"/admin/product?id={pid}", stock=-3, **edit)
        self.assertEqual(self.stock(pid), 2)
        self.assertIn("below zero", self.admin.post(f"/admin/product?id={pid}", stock=-3, **edit))
        self.admin.post("/admin/product/delete", id=pid)
        self.assertNotIn("Edited thing", Browser().open("/"))


if __name__ == "__main__":
    unittest.main()
