//! case: s28_3_0201
//! doc: spec
//! section: 28.3
//! title: a class witness of a bare-T-returning static interface member is not a sourceless factory
//! rule: A static method that implements a static interface member (§11.8) is read by that member's declared
//!   return and by the parameters the member's row counts, in its body and at every call
//! cites: 28.3.6, 11.8
//! expect: accept
//! issue: 5818
module Conf;

public interface IPick<T>
  static method Pick(a: T, b: T): T;
end IPick;

public class Item: IPick<Item>
  public constructor()
  end constructor;

  public static method Pick(a: Item, b: Item): Item => a;

  public method Size(): int => 1;
end Item;
