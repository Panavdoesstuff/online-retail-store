-- Money is stored as whole paise (1/100 of a rupee) so there is no rounding.
SET NAMES utf8mb4;

CREATE TABLE users (
    id            BIGINT AUTO_INCREMENT PRIMARY KEY,
    name          VARCHAR(80)  NOT NULL,
    email         VARCHAR(190) NOT NULL UNIQUE,
    password_hash VARCHAR(255) NOT NULL,
    role          ENUM('customer','admin') NOT NULL DEFAULT 'customer',
    failed_logins INT NOT NULL DEFAULT 0,
    locked_until  DATETIME NULL,
    created_at    DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
);

-- Only a SHA-256 of the cookie is stored, so a leaked table can't be used to log in.
CREATE TABLE sessions (
    token_hash CHAR(64) PRIMARY KEY,
    user_id    BIGINT NOT NULL,
    csrf       CHAR(64) NOT NULL,
    expires_at DATETIME NOT NULL,
    FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
);

-- "Deleting" a product sets active = 0, because old orders still refer to it.
CREATE TABLE products (
    id          BIGINT AUTO_INCREMENT PRIMARY KEY,
    name        VARCHAR(120) NOT NULL,
    category    VARCHAR(60)  NOT NULL,
    description VARCHAR(500) NOT NULL DEFAULT '',
    price       BIGINT NOT NULL CHECK (price > 0),
    stock       INT    NOT NULL CHECK (stock >= 0),
    low_stock   INT    NOT NULL DEFAULT 5,
    active      TINYINT NOT NULL DEFAULT 1
);

CREATE TABLE cart_items (
    user_id    BIGINT NOT NULL,
    product_id BIGINT NOT NULL,
    quantity   INT NOT NULL CHECK (quantity > 0),
    PRIMARY KEY (user_id, product_id),
    FOREIGN KEY (user_id)    REFERENCES users(id) ON DELETE CASCADE,
    FOREIGN KEY (product_id) REFERENCES products(id)
);

CREATE TABLE orders (
    id         BIGINT AUTO_INCREMENT PRIMARY KEY,
    user_id    BIGINT NOT NULL,
    status     ENUM('PLACED','CONFIRMED','SHIPPED','DELIVERED','CANCELLED') NOT NULL DEFAULT 'PLACED',
    total      BIGINT NOT NULL,
    ship_name  VARCHAR(80)  NOT NULL,
    ship_phone VARCHAR(20)  NOT NULL,
    ship_addr  VARCHAR(300) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    INDEX (status), INDEX (created_at),
    FOREIGN KEY (user_id) REFERENCES users(id)
);

-- Name and price are copied so later product edits don't change old orders.
CREATE TABLE order_items (
    order_id   BIGINT NOT NULL,
    product_id BIGINT NOT NULL,
    name       VARCHAR(120) NOT NULL,
    price      BIGINT NOT NULL,
    quantity   INT NOT NULL,
    PRIMARY KEY (order_id, product_id),
    FOREIGN KEY (order_id)   REFERENCES orders(id),
    FOREIGN KEY (product_id) REFERENCES products(id)
);

-- Simulated payments. The card number itself is never stored.
CREATE TABLE payments (
    order_id   BIGINT PRIMARY KEY,
    amount     BIGINT NOT NULL,
    card_last4 CHAR(4) NOT NULL,
    status     ENUM('PENDING','PAID','DECLINED','REFUNDED') NOT NULL DEFAULT 'PENDING',
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    FOREIGN KEY (order_id) REFERENCES orders(id)
);

-- One row per status change: this is the tracking timeline.
CREATE TABLE order_events (
    id         BIGINT AUTO_INCREMENT PRIMARY KEY,
    order_id   BIGINT NOT NULL,
    status     VARCHAR(20)  NOT NULL,
    note       VARCHAR(200) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (order_id) REFERENCES orders(id)
);
