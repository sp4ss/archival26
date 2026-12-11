module {
  func.func @decide(%amount: f64, %risk_score: f64, %country: i64, %merchant_category: i64, %customer_id: i64) -> i32 attributes {llvm.emit_c_interface} {
  %true = arith.constant 1 : i1
  %v0 = arith.constant 100.0 : f64
  %v1 = arith.cmpf ogt, %amount, %v0 : f64
  %v2 = arith.constant 662342539151637017 : i64
  %v3 = arith.cmpi eq, %country, %v2 : i64
  %v4 = arith.constant 652792181150888521 : i64
  %v5 = arith.cmpi eq, %country, %v4 : i64
  %v6 = arith.ori %v3, %v5 : i1
  %v7 = arith.andi %v1, %v6 : i1
  %v8 = arith.constant 7.0 : f64
  %v9 = arith.cmpf oge, %risk_score, %v8 : f64
  %v10 = arith.constant 5561890133762902232 : i64
  %v11 = arith.cmpi eq, %merchant_category, %v10 : i64
    cf.cond_br %v7, ^rule0, ^next0
  ^rule0:
    %decision0 = arith.constant 2 : i32
    func.return %decision0 : i32
  ^next0:
    cf.cond_br %v9, ^rule1, ^next1
  ^rule1:
    %decision1 = arith.constant 1 : i32
    func.return %decision1 : i32
  ^next1:
    cf.cond_br %v11, ^rule2, ^next2
  ^rule2:
    %decision2 = arith.constant 0 : i32
    func.return %decision2 : i32
  ^next2:
    %default = arith.constant 1 : i32
    func.return %default : i32
  }
}
