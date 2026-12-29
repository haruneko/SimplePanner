#pragma once

// テスト中の operator new の呼び出し回数(スレッドごと)。実体は alloc_counter.cpp。
long allocationCount() noexcept;
