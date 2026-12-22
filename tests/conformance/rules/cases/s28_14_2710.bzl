//! case: s28_14_2710
//! doc: spec
//! section: 28.14
//! title: a static factory returns a constructed holder of its class-typed scoped parameter
//! rule: a static factory, `public static method Open(scoped c: Customer): owned Account => new Account(scoped c);`, is the spelling that stores
//! cites: 28.14
//! expect: run
//! stdout: 200
//! issue: 9275
module Conf;

public class Customer
  public Hits: int := 0;
end Customer;

public class Account
  private _c: Customer;
  public constructor(scoped c: Customer)
    _c := c;
  end constructor;
  public method Touch()
    _c.Hits := _c.Hits + 1;
  end Touch;
end Account;

public static class Bank
  public static method Open(scoped c: Customer): owned Account => new Account(scoped c);
end Bank;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var c := new Customer();
      using var a := Bank.Open(scoped c);
      a.Touch();
      total := total + c.Hits;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
