# Tateyama 追加コンポーネント機構

## この文書について

この文書は、Tsurugi のビルドに対し、外部から Tateyama のコンポーネントを追加して、Tsurugi に組み込むための手順や仕組みの概要を説明する。

## 目的

Tateyama 追加コンポーネント機構 (以下、本機構) は、既存の Tsurugi のソースコードに手を加えずに、拡張版の Tsurugi をパッケージングできるようにすることを目的とする。

具体的には、パッケージングされた Tsurugi のバイナリに対して後から Tateyama のコンポーネント群を追加し、Tsurugi の起動時に有効化させることができる。

> [!NOTE]
> Tsurugi のほとんどの機能は Tateyama のコンポーネントの組み合わせで実現している。
> 例えば、 SQL 実行エンジンや IPC 通信などの主要機能であっても、コンポーネントの一種であるリソース・サービス・エンドポイントの組み合わせで実現している。

## 対象

本機構を利用して拡張版の Tsurugi を開発するには、以下の知識を必要とする:

* 通常版の Tsurugi のビルド方法
* Tateyama のコンポーネントの開発方法
* Tateyama の追加コンポーネントの登録方法

上記のうち、末尾の「Tateyama の追加コンポーネントの登録方法」に関して、本文書で詳しく説明する。

なお、拡張版の Tsurugi を利用する上では、本機構に関する知識は不要である。
通常の Tsurugi と同様の起動方法で起動すると、追加したコンポーネントも自動で有効化される。
通常の Tsurugi の利用方法と、拡張したコンポーネント特有の利用方法の知識のみが必要となる。

## 用語

* 標準コンポーネント: Tsurugi のビルドに含まれ、サーバーが常に登録するコンポーネント（resource、service、endpoint）
* 追加ライブラリ: 追加コンポーネントを含む共有ライブラリ（`.so`）
* 追加コンポーネント: 追加ライブラリが登録するコンポーネント
* 既定値のディレクトリ: インストール先の `share/tsurugi/defaults/`。ここに置いた `*.ini` は、設定の既定値として読まれる

## 追加コンポーネントの開発手順

Tsurugi に登録する追加コンポーネントを開発する手順は、次の通りである。

1. [Tateyama コンポーネントの定義](#tateyama-コンポーネントの定義)
2. [エントリポイントの作成](#エントリポイントの作成)
3. [追加ライブラリの配置](#追加ライブラリの配置)
4. [設定の既定値の登録](#設定の既定値の登録)

### Tateyama コンポーネントの定義

Tateyama コンポーネントは、以下のいずれかの C++ クラスのサブクラスとして作成する。

| クラス | 種類 | 概要 |
| --- | --- | --- |
| `tateyama::framework::endpoint` | エンドポイント | クライアントとの通信を行うコンポーネント |
| `tateyama::framework::service` | サービス | クライアントからのリクエストに対し、処理を行うコンポーネント |
| `tateyama::framework::resource` | リソース | 上記エンドポイントやサービスが利用するリソースを管理するコンポーネント |

なお、サービスやリソースを追加コンポーネントとして定義する際には、`id()` 関数をオーバーライドし `component::max_system_reserved_id` (`255`) より大きな値を返すようにする必要がある。
`255` 以下の値は標準コンポーネントの ID として予約されており、追加コンポーネントでは使用できない (エラーとなる)。

また、同じ種類のコンポーネントの間で ID が重複しないようにする必要がある。

以下は、Tsurugi の起動時にログを出力するリソースの例である:

```cpp
#include <memory>
#include <string>
#include <string_view>

#include <glog/logging.h>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/resource.h>

class example_resource : public tateyama::framework::resource {
public:
    // additional components use IDs larger than component::max_system_reserved_id (255)
    static constexpr id_type tag = 10000;

    [[nodiscard]] id_type id() const noexcept override { return tag; }

    bool setup(tateyama::framework::environment& env) override {
        auto* section = env.configuration()->get_section("example_component");
        if (section == nullptr) {
            LOG(ERROR) << "example_component: missing configuration section [example_component]";
            return false;
        }
        message_ = section->get<std::string>("message").value_or("");
        LOG(INFO) << "example_component: setup, id=" << id() << ", message=" << message_;
        return true;
    }

    bool start(tateyama::framework::environment&) override { return true; }

    bool shutdown(tateyama::framework::environment&) override { return true; }

    [[nodiscard]] std::string_view label() const noexcept override { return "example_component"; }

private:
    std::string message_{};
};
```

### エントリポイントの作成

本機構の追加コンポーネントとして Tateyama のコンポーネントを登録するには、専用のエントリポイントを定義してその中で行う。

エントリポイントの定義はグローバル名前空間に以下の関数を定義する形で行う (`tateyama/framework/component_registrar.h` のインクルードが必要):

```cpp
#include <tateyama/framework/component_registrar.h>

extern "C" void tateyama_register_components(tateyama::framework::component_registrar& registrar) {
    // ここで追加コンポーネントを登録する
}
```

引数の `component_registrar` は、定義したコンポーネントを Tsurugi に登録するためのオブジェクトで、ここで登録したオブジェクトは Tsurugi の起動時に有効化される。
同オブジェクトは以下のような関数が利用可能である:

| 関数 | 概要 |
| --- | --- |
| `add_endpoint()` | エンドポイントを登録する |
| `add_service()` | サービスを登録する |
| `add_resource()` | リソースを登録する |

本機構は、追加ライブラリを動的ロードしたのちに、そのライブラリに含まれる上記のエントリポイントを呼び出す。
エントリポイントの関数内では、複数のコンポーネントを登録してもよい。

以下は、前節で定義したコンポーネントを追加コンポーネントとして登録する例である:

```cpp
#include <memory>

#include <tateyama/framework/component_registrar.h>

extern "C" void tateyama_register_components(tateyama::framework::component_registrar& registrar) {
    registrar.add_resource(std::make_shared<example_resource>());
}
```

### 追加ライブラリの配置

追加コンポーネントを含む共有ライブラリを追加ライブラリと呼び、これをインストール先の `lib/` に配置する。

本ライブラリには Tateyama コンポーネントの定義が含まれる関係上、ライブラリの依存先に `tateyama-shirakami-engine` を含める (CMake の場合)。

以下は、CMake のインストールコマンドで追加ライブラリを `lib/` に配置する例である。

```cmake
find_package(tateyama-shirakami REQUIRED)
find_package(glog REQUIRED)

add_library(example-component MODULE example_component.cpp)
target_link_libraries(example-component
    PRIVATE tateyama-shirakami-engine
    PRIVATE glog::glog
)
set_target_properties(example-component
    PROPERTIES
        OUTPUT_NAME "tsurugi-example-component"
        # export only the entry function
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        # find the libraries in the same directory, even if the installation directory is moved
        INSTALL_RPATH "\$ORIGIN"
)

install(TARGETS example-component LIBRARY DESTINATION lib)
```

上記のコマンドを追加し、CMake によるインストール (`cmake --install`) を行う際に、インストール先を既存の Tsurugi のインストール先と同じにすることで、追加ライブラリが正しく配置される。

> [!NOTE]
> 追加ライブラリが、`lib/` に一緒に配置する自身の共有ライブラリに依存する場合には、追加ライブラリの `RPATH` (`RUNPATH`) に `$ORIGIN` を含める必要がある。
> 含めない場合は、インストールを移動しなくてもその依存を見つけられずに起動に失敗し、絶対パスを指定した場合は、インストールを移動すると起動に失敗する。
> 依存が Tsurugi 自身の読み込むライブラリ (Tateyama や glog など) のみであればこの指定がなくても動作するが、Tsurugi のインストールを再配置できるように、`$ORIGIN` を含めることを推奨する。

<!-- -->

> [!NOTE]
> 例では `MODULE` を用いて追加ライブラリをビルドしているが、このライブラリを参照するほかのライブラリが存在する場合、`SHARED` 等を指定する必要がある。
> また、追加ライブラリ内で単体テストを行う場合は、[追加ライブラリ内での単体テスト](#追加ライブラリ内での単体テスト)を参照。

### 設定の既定値の登録

追加ライブラリはインストール先に配置しただけでは Tsurugi からは読み込まれず、構成定義 (`tsurugi.ini`) の既定値に追加ライブラリ用の設定を追加することで有効化できる。

既定値の定義は `*.ini` ファイルに記述し、そこに記述したセクションとキーが追加コンポーネントから利用可能になり、記述したそれぞれの値が既定値として扱われる。

追加ライブラリごとに、他の追加ライブラリと重複しない新しいセクションが少なくとも1つは必要となる。
また、そのセクションには以下の設定を記載すること:

| キー名 | 値 |
| --- | --- |
| `dev_additional_library` | 追加ライブラリのファイル名 (例: `libmy-component.so`) |

既定値を定義する `*.ini` ファイルは拡張対象の Tsurugi パッケージの、既定値のディレクトリに置くことで有効化される。

`dev_additional_library` を持たないセクションを別途記載しても構わない。
ただし、他の既定値に登録済みのセクション名と重複しないようにする必要がある。

以下は、追加コンポーネントの既定値のファイルの例である。

`example_component.ini`:

```ini
[example_component]
message=hello
dev_additional_library=libtsurugi-example-component.so
```

また、以下は上記のファイルを配置するための `CMakeLists.txt` の記述例である。

```cmake
install(FILES example_component.ini DESTINATION share/tsurugi/defaults)
```

上記を追加し、CMake によるインストール (`cmake --install`) を行う際に、インストール先を既存の Tsurugi のインストール先と同じにすることで、既定値のディレクトリにファイルが正しく登録される。

既定値が正しく登録されたかどうかを確認するには、作成した Tsurugi のパッケージにある `tgctl` コマンドを利用し、`tgctl config defaults --show-dev` を実行する。
すると既定値の一覧を表示するので、その中から追加ライブラリのセクションを確認することができる。

なお、既定値を定義する `*.ini` のファイル名については [既定値のファイルの命名に関する指針](./default-configuration-ja.md) を参照。

> [!NOTE]
> 本機構は、既定値として登録した `dev_additional_library` を持つセクションを探し、インストールディレクトリ配下の `lib/` ディレクトリからそのキーの設定値と同じ名前を持つ追加ライブラリを読み込む。
>
> 追加ライブラリを配置したが有効化したくない場合には、 `tsurugi.ini` 上で対象セクションの `dev_additional_library` の値を空にすることで無効化できる。
>
> 詳しくは、[挙動の解説](#挙動の解説) を参照。

## 追加コンポーネントのサンプル

tateyama-bootstrap の `examples/example-component/` に、ID と設定の値をログに出すだけの追加コンポーネントがある。
tateyama-bootstrap を `-DINSTALL_EXAMPLES=ON` でビルドすると、追加ライブラリを `lib/` に、既定値のファイルを既定値のディレクトリに入れる。
ビルドとインストールの手順、起動時のログ、設定の変更方法は、同ディレクトリの `README.md` を参照。

## 挙動の解説

本機構の挙動のうち、仕様として固定しているものや、特に注意が必要なものを以下に示す。

### 既定値の登録順序

既定値のディレクトリに配置した `*.ini` ファイルは、ファイル名のバイト順 (昇順) で読み込まれる。
また、ファイル内のセクションは、ファイル内の出現順で読み込まれる。

全てのセクションは、上記の順序で読み込まれた順に整列する。
セクションが重複している場合、エラーとなる。

> [!NOTE]
> ファイル名に `foo_00.ini`, `foo_01.ini` のように番号を追加することで、読み込み順序を制御できる。
> バイト順で比較するため、番号の桁はそろえること (`foo_9.ini` は `foo_10.ini` より後になる)。

### 追加ライブラリの探索

追加ライブラリは以下の手順で探索する。

1. 既定値のすべてのセクションから `dev_additional_library` のキーを探す
2. 既定値の `dev_additional_library` が定義されたセクションを、セクションの順番に読み出す
3. 当該セクションの `dev_additional_library` の値 (前後の空白文字は除去する) が空文字でなければ、インストール先の `lib/` からその値を名前に持つライブラリを読み込む
4. ライブラリの読み込みに成功した場合、そのライブラリのエントリポイントを探す
5. そのライブラリのエントリポイントが存在する場合、その関数を呼び出す

本機構は、上記によって追加されたコンポーネントを、リソース、サービス、エンドポイントごとに、その登録順に初期化する。
また、すべてのリソースの初期化、すべてのサービスの初期化、すべてのエンドポイントの初期化の順で行う。
追加コンポーネントは標準コンポーネントの後に登録されるため、各種類の中で標準コンポーネントより後に初期化される。

リソース間に初期化の順序がある場合には、[既定値の登録順序](#既定値の登録順序) を調整することでその初期化順序を制御できる。

なお、終了時には初期化と逆順に各コンポーネントの終了処理が行われる。
そのため、追加コンポーネントの終了処理は、同じ種類の標準コンポーネントより先に行われる。

### 失敗時の挙動

以下の場合にはエラーとなり、Tsurugi の起動に失敗する:

* `dev_additional_library` の値がファイル名でない場合
  * 区切り文字 `/` を含む値
  * `.`, `..`
* 追加ライブラリが見つからない場合
  * `dev_additional_library` が指すファイル名が、インストール先の `lib/` に存在しない
* 追加ライブラリのロードに失敗した場合
  * 追加ライブラリが依存するライブラリが見つからない場合を含む ([追加ライブラリの配置](#追加ライブラリの配置) の `RPATH` の注記を参照)
* 同じ追加ライブラリが複数回指定された場合
  * 複数のセクションに同じ値を指定した場合や、シンボリックリンクなどの別名で同じファイルを指定した場合
* 追加ライブラリが正しい [エントリポイント](#エントリポイントの作成) を定義しない場合
* 追加ライブラリのエントリポイント内でエラーが発生した場合
  * サービスやリソースの `id()` 関数が `component::max_system_reserved_id`（255）以下の値を返す場合
  * サービスやリソースの `id()` 関数が同じ種類のコンポーネントと重複する値を返す場合
  * エントリポイントが例外を送出した場合
  * `component_registrar` が提供する関数内で例外が発生した場合 (エントリポイント内で例外を捕捉してもエラーとなる)
* 追加コンポーネントの初期化に失敗した場合

上記の場合はいずれも、エラーレベルのログを出力後に Tsurugi の起動に失敗する。

下記は、Tsurugi のログの初期化前にエラーとなるため、Tsurugi のログには出力されない。

* 既定値のディレクトリに配置したファイルが INI ファイルとして正しくない場合
* 既定値のディレクトリに配置したファイルがセクションに属さないキーを含む場合
* 既定値のディレクトリに配置したファイルが、組み込みの既定値と同名のセクションを定義する場合
* 既定値のディレクトリに配置したファイルが、他のファイルと同名のセクションを定義する場合

上記の確認を行う場合、 `tgctl config defaults --show-dev` を利用することで、標準エラー出力にエラー情報を出力できる。

以下の場合には Tsurugi は起動するが、追加コンポーネントは有効化されない:

* 既定値のディレクトリに対し、追加ライブラリの既定値のファイルが配置されていない場合
  * 既定値のファイルが既定値のディレクトリの直下に存在しない場合
  * 既定値のファイルが `*.ini` 以外のファイル名であった場合
* 追加ライブラリに対する `dev_additional_library` の既定値が空の場合
* 追加ライブラリに対する `dev_additional_library` が `tsurugi.ini` によって上書きされて空になっている場合

### 注意すべき点

* 追加ライブラリは、拡張対象の Tsurugi に対してビルドする必要がある
  * 異なる Tsurugi のビルドに対してビルドした追加ライブラリは正しく動作しない可能性がある
  * また、その際にも明示的なチェックは行われず、挙動については予測できない
* 追加ライブラリのビルド時には、 `-fvisibility=hidden` を指定することを推奨する
  * これを指定することで、追加ライブラリ内で定義する関数がライブラリの外に漏れなくなり、ロード時の不整合が減らせる
  * なお、エントリポイントの `tateyama_register_components` は、上記の構成であっても自動的に公開の設定になる (`component_registrar.h` 内で visibility を直接指定している)
  * CMake での上記の指定方法は [追加ライブラリの配置](#追加ライブラリの配置) を参照
* 追加ライブラリのインストール先は `lib` ディレクトリを直接指定すること
  * `CMAKE_INSTALL_LIBDIR` などを利用すると、環境によっては `lib64` などの名前になって追加ライブラリとして扱われなくなる
  * また、 `lib` のサブディレクトリに配置した場合、追加ライブラリとして指定できない (`dev_additional_library` はサブディレクトリのパスを指定できない)
* 追加ライブラリはロードされたのち、Tsurugi のプロセス終了まで閉じない
* Protocol Buffers の生成コードを含む追加ライブラリは、次節 [Protocol Buffers を利用する追加ライブラリ](#protocol-buffers-を利用する追加ライブラリ) の規則に従うこと

### 追加ライブラリ内での単体テスト

追加ライブラリのビルド時に `-fvisibility=hidden` を指定した場合、追加ライブラリ内の関数は既定で非公開となるため、単体テストを行う際には以下のいずれかが必要となる:

* 単体テスト対象のシンボルを公開する
* オブジェクトライブラリを単体テストとリンクする
* 単体テスト用に visibility を変更してビルドする (非推奨)

以下は、CMake でオブジェクトライブラリを用いて追加ライブラリの単体テストを行う場合の構成例である。
[追加ライブラリの配置](#追加ライブラリの配置) の例のうち、`example-component` を定義する部分 (`add_library` から `set_target_properties` まで) をこれに置き換える:

```cmake
add_library(example-component-objects OBJECT example_component.cpp)
target_link_libraries(example-component-objects
    PUBLIC tateyama-shirakami-engine
    PUBLIC glog::glog
)
set_target_properties(example-component-objects
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        # visibility is decided when compiling, so specify it on the object library
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
)

# the additional library
add_library(example-component MODULE)
target_link_libraries(example-component PRIVATE example-component-objects)
set_target_properties(example-component
    PROPERTIES
        OUTPUT_NAME "tsurugi-example-component"
        # find the libraries in the same directory, even if the installation directory is moved
        INSTALL_RPATH "\$ORIGIN"
)

# the tests
add_executable(example-component-test example_component_test.cpp)
target_link_libraries(example-component-test PRIVATE example-component-objects)
```

上記のように、オブジェクトライブラリのターゲットを `*-objects` として定義し、成果物のライブラリ (`MODULE`) とテスト用の実行ファイルからリンクする。

`-fvisibility=hidden` に該当する `CXX_VISIBILITY_PRESET hidden` や、`VISIBILITY_INLINES_HIDDEN ON` の指定はオブジェクトライブラリ側に行い、`MODULE` 側にはそれ以外の設定を行う。

このように書けば、テスト (例では `example-component-test`) はライブラリの内部関数にアクセスできる。
なお、この形のテストは追加ライブラリとしての読み込みを経由しないため、追加ライブラリとして読み込めることは別途確認すること。

> [!NOTE]
> オブジェクトライブラリを経由しない場合、`MODULE` ではなく `SHARED` のライブラリとしてビルドする必要がある。

### Protocol Buffers を利用する追加ライブラリ

追加ライブラリが Protocol Buffers の生成コード (`*.pb.cc`) を含む場合は、以下の規則に従うこと。

1. `*.proto` は、その追加ライブラリに固有のディレクトリとパッケージ (名前空間) に置く
   * 例: ファイルを `my_component/request.proto` に配置し、パッケージとして `package my_component.proto;` を指定する
   * Tsurugi 自身やほかの追加ライブラリと、`*.proto` のファイル名 (`protoc` の `-I` からの相対パス) や、メッセージの完全修飾名を重複させない
2. ほかのライブラリと同じ `*.proto` を利用する場合は、その生成コードを自分で生成せず、生成コードを含む共有ライブラリにリンクする
   * ほかのライブラリの `*.proto` を import してもよいが、import する側では、import した `*.proto` のコードを生成しないこと
     * `protoc` には自身の `*.proto` のみを指定し、import する `*.proto` は `-I` で参照できるようにするだけにする
   * Tsurugi 自身が持つ `*.proto` を利用する場合は、Tsurugi のライブラリにリンクする
   * 複数の追加ライブラリで同じ `*.proto` を利用する場合は、その生成コードを 1 つの共有ライブラリにまとめて `lib/` に配置し、各追加ライブラリからリンクする
     * 追加ライブラリの `RPATH` には `$ORIGIN` を含めること
   * Well-Known Types (`google/protobuf/*.proto`) は自分で生成せず、libprotobuf に含まれるものを利用する
3. 追加ライブラリは `-fvisibility=hidden` でビルドする
   * 例外的に、上記「複数の追加ライブラリで同じ `*.proto` を利用する場合」で切り出した、追加ライブラリが参照する共有ライブラリは `-fvisibility=hidden` を指定せずにビルドする
     * 生成コードのクラスや関数は、リンクする追加ライブラリから参照されるため、公開しておく必要がある

これらの規則が必要なのは、生成コードが、ロード時に自身の `*.proto` の定義を libprotobuf 内の記述子のデータベースに登録するためである。
記述子のデータベースはプロセス全体で 1 つしかなく、追加ライブラリを個別にロードしても分離されない。また、同じファイル名や同じメッセージ名を二重に登録することはできない。

規則に反した場合の主な症状と対処は以下のとおり。

| 症状 | 原因 | 対処 |
| --- | --- | --- |
| ロード時に `Symbol name "<メッセージ名>" conflicts with the existing symbol ...` を出力してプロセスが異常終了する | ファイル名の異なる `*.proto` で、同じ完全修飾名のメッセージを定義している | 規則 1 |
| ロード時に `File already exists in database: <ファイル名>` を出力してプロセスが異常終了する | 同じ `*.proto` の生成コードを、複数のライブラリがそれぞれ含んでいる | 規則 2 |
| Tsurugi は起動するが、メッセージを使用した時点で異常終了する | Tsurugi 自身と同じファイル名の `*.proto` を含み、かつ `-fvisibility=hidden` でビルドしていないため、Tsurugi 側の定義が使われている | 規則 1、規則 3 |

なお、ロードの直前に情報レベルのログで、読み込まれる追加ライブラリのパスが出力される (`loading additional library: ...`) ため、ロード時のエラーはそれらを参考にできる可能性がある。
