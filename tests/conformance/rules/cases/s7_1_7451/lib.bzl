module L;
public interface IV method Sum(): int; end IV;
public class Impl: IV
  public method Sum(): int return 3; end Sum;
end Impl;
public class Holder
  public pre: int := 7;
  public owned l: Array<int>?;
  public owned d: Dictionary<string, int>?;
  public owned i: IV?;
  public o: Object?;
  public post: int := 21;
  public constructor()
    l := new Array<int>();
    l!.Add(4);
    d := new Dictionary<string, int>();
    i := new Impl();
  end constructor;
end Holder;
public class GH<T>
  public pre: int := 7;
  public owned l: Array<T>?;
  public owned i: IV?;
  public v: T?;
  public post: int := 21;
end GH;
