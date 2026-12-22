module Lib;
public class B
  public constructor()
  end constructor;
  public method Q<U>(e: U, a: int): int => 1;
  public method Q<U>(e: U, a: string): int => 2;
  public static method Z<U>(e: U, a: int): int => 3;
  public static method Z<U>(e: U, a: string): int => 4;
end B;
