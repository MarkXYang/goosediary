package io.github.markxyang.goosediary

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.viewModels
import androidx.compose.material3.MaterialTheme
import io.github.markxyang.goosediary.ui.DiaryViewModel
import io.github.markxyang.goosediary.ui.GooseDiaryApp

class MainActivity : ComponentActivity() {
    private val viewModel: DiaryViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme {
                GooseDiaryApp(vm = viewModel)
            }
        }
    }
}
