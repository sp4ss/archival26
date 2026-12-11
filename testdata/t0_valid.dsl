allow amount > 100 and country in ["US", "CA"];
review not (risk.score >= 7);
block merchant.category in ["adult", "gambling"];
allow customer.id = "cus_123";
review amount <= 0.01 or country = "GB"
